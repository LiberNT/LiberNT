/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that the work to lay out a long text grows with its length and that its lines stay the same
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <objidl.h>
#include <gdiplus.h>

#define LONG_LENGTH 16000
#define MAX_LINES 100

typedef BOOL (WINAPI *PGET_TEXT_EXTENT_EX_POINT)(HDC, LPCWSTR, INT, INT, LPINT, LPINT, LPSIZE);

static GpGraphics *Graphics;
static GpFont *Font;
static GpStringFormat *Format;
static PGET_TEXT_EXTENT_EX_POINT RealGetTextExtentExPoint;
static LONGLONG Measured;

static BOOL WINAPI CountTextExtentExPoint(HDC Dc, LPCWSTR Text, INT Count, INT Room, LPINT Fit, LPINT Positions,
                                          LPSIZE Size)
{
    Measured += Count;
    return RealGetTextExtentExPoint(Dc, Text, Count, Room, Fit, Positions, Size);
}

static INT ReplaceImport(HMODULE Module, PVOID Old, PVOID New)
{
    PBYTE Base = (PBYTE)Module;
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    PIMAGE_IMPORT_DESCRIPTOR Import = (PIMAGE_IMPORT_DESCRIPTOR)(Base + Directory->VirtualAddress);
    DWORD Protection, Unused;
    INT Replaced = 0;
    PVOID *Address;

    if (!Directory->VirtualAddress)
        return 0;

    for (; Import->FirstThunk; Import++)
    {
        for (Address = (PVOID *)(Base + Import->FirstThunk); *Address; Address++)
        {
            if (*Address != Old)
                continue;
            if (!VirtualProtect(Address, sizeof(*Address), PAGE_READWRITE, &Protection))
            {
                ok(FALSE, "The import could not be made writable, error %lu\n", GetLastError());
                continue;
            }
            *Address = New;
            ok(VirtualProtect(Address, sizeof(*Address), Protection, &Unused),
               "The protection of the import was not restored, error %lu\n", GetLastError());
            Replaced++;
        }
    }
    return Replaced;
}

static BOOL SetFlags(INT Flags)
{
    GpStatus Status = GdipSetStringFormatFlags(Format, StringFormatFlagsLineLimit | Flags);

    ok(Status == Ok, "Setting the format flags 0x%x returned %d\n", Flags, Status);
    return Status == Ok;
}

static BOOL Measure(PCWSTR Text, INT Length, REAL Width, INT *Fitted, INT *Lines)
{
    RectF Layout = { 0.0f, 0.0f, Width, 0.0f }, Bounds;
    GpStatus Status;

    *Fitted = *Lines = 0;
    Status = GdipMeasureString(Graphics, Text, Length, Font, &Layout, Format, &Bounds, Fitted, Lines);
    ok(Status == Ok, "Measuring %d characters returned %d\n", Length, Status);
    return Status == Ok;
}

static void TestWork(PWSTR Text, BOOL Counted)
{
    static const struct
    {
        INT Paragraph;
        REAL Width;
        INT Flags;
        INT Accent;
    } Tests[] =
    {
        { 60, 600.0f, 0, 0 },
        { 60, 100000.0f, 0, 0 },
        { 60, 600.0f, StringFormatFlagsNoWrap, 0 },
        { 1000, 600.0f, 0, 0 },
        { LONG_LENGTH + 1, 600.0f, 0, 0 },
        { LONG_LENGTH + 1, 1000000.0f, 0, 0 },
        { 60, 600.0f, 0, 120 },
        { LONG_LENGTH + 1, 600.0f, 0, 120 },
        { 60, 600.0f, 0, LONG_LENGTH - 2 },
    };
    INT i, j, Fitted, Lines;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        for (j = 0; j < LONG_LENGTH; j++)
            Text[j] = (j % Tests[i].Paragraph == Tests[i].Paragraph - 1) ? L'\n' : (j % 7 == 6) ? L' ' : L'a' + j % 26;
        for (j = 1; Tests[i].Accent && j < LONG_LENGTH; j += Tests[i].Accent)
            Text[j] = L'\x00e9';

        if (!SetFlags(Tests[i].Flags))
            continue;
        Measured = 0;
        if (!Measure(Text, LONG_LENGTH, Tests[i].Width, &Fitted, &Lines))
            continue;
        ok(Fitted == LONG_LENGTH, "Test %d: %d characters fitted\n", i, Fitted);
        if (!Counted)
            continue;
        trace("Test %d: %d characters were measured\n", i, (INT)min(Measured, MAXLONG));
        ok(Measured >= LONG_LENGTH, "Test %d: only %d characters were measured\n", i, (INT)Measured);
        ok(Measured <= 4 * (LONGLONG)LONG_LENGTH, "Test %d: %d characters were measured for a text of %d\n",
           i, (INT)min(Measured, MAXLONG), LONG_LENGTH);
    }
    SetFlags(0);
}

static void TestLineLength(PWSTR Text)
{
    static const INT Lengths[] = { 1, 2, 127, 128, 129, 255, 256, 257, 511, 512, 513, 1000 };
    RectF Layout = { 0.0f, 0.0f, 0.0f, 0.0f }, Bounds;
    INT i, Fitted, Lines;
    GpStatus Status;

    for (i = 0; i < 4000; i++)
        Text[i] = L'm';

    for (i = 0; i < ARRAYSIZE(Lengths); i++)
    {
        Layout.Width = Layout.Height = 0.0f;
        Status = GdipMeasureString(Graphics, Text, Lengths[i], Font, &Layout, Format, &Bounds, &Fitted, &Lines);
        ok(Status == Ok && Fitted == Lengths[i] && Lines == 1,
           "%d characters: status %d, %d fitted on %d lines\n", Lengths[i], Status, Fitted, Lines);
        if (Status != Ok)
            continue;

        Layout.Width = Bounds.Width * (Lengths[i] + 0.5f) / Lengths[i];
        Layout.Height = Bounds.Height * 1.5f;
        Status = GdipMeasureString(Graphics, Text, Lengths[i] * 4, Font, &Layout, Format, &Bounds, &Fitted, &Lines);
        ok(Status == Ok && Fitted == Lengths[i] && Lines == 1,
           "A line of %d characters: status %d, %d fitted on %d lines\n", Lengths[i], Status, Fitted, Lines);
    }
}

static BOOL GetBreaks(PCWSTR Text, INT Length, REAL Width, INT *Breaks, INT *Count)
{
    RectF Layout = { 0.0f, 0.0f, Width, 0.0f }, Bounds;
    INT i, Lines;
    GpStatus Status;
    REAL Height;

    Status = GdipMeasureString(Graphics, Text, Length, Font, &Layout, Format, &Bounds, NULL, Count);
    ok(Status == Ok && *Count > 0 && *Count <= MAX_LINES, "%d characters: status %d, %d lines\n",
       Length, Status, *Count);
    if (Status != Ok || *Count <= 0 || *Count > MAX_LINES)
        return FALSE;

    Height = Bounds.Height / *Count;
    for (i = 0; i < *Count; i++)
    {
        Layout.Height = Height * (i + 1.5f);
        Status = GdipMeasureString(Graphics, Text, Length, Font, &Layout, Format, &Bounds, &Breaks[i], &Lines);
        ok(Status == Ok && Lines == i + 1, "Line %d of %d: status %d, %d lines\n", i, *Count, Status, Lines);
        if (Status != Ok || Lines != i + 1)
            return FALSE;
    }
    return TRUE;
}

static void TestParagraphs(PWSTR Text)
{
    static const PCWSTR Words[] = { L"abcdef ", L"\x00e9t\x00e9 \x00e0 ", L"\xd83d\xde00", L"\x4e2d\x6587" };
    static const REAL Widths[] = { 600.0f, 100000.0f };
    INT i, j, k, Length, Start, Size, Newline, Lines, AllLines, Breaks[MAX_LINES], Expected[MAX_LINES], Ends[MAX_LINES];
    BOOL Success;

    for (i = 0; i < ARRAYSIZE(Words); i++)
    {
        for (j = 0; j < ARRAYSIZE(Widths); j++)
        {
            Length = AllLines = 0;
            Success = TRUE;
            for (Size = 127; Size <= 130 && Success; Size++)
            {
                Start = Length;
                Text[Length++] = L'x';
                for (k = 0; k < Size - 1; k++)
                    Text[Length++] = Words[i][k % lstrlenW(Words[i])];
                if (IS_HIGH_SURROGATE(Text[Length - 1]))
                    Length--;
                Success = GetBreaks(Text + Start, Length - Start, Widths[j], Breaks, &Lines);
                ok(AllLines + Lines <= MAX_LINES, "%d lines are too many\n", AllLines + Lines);
                if (!Success || AllLines + Lines > MAX_LINES)
                {
                    Success = FALSE;
                    break;
                }
                Newline = Length;
                if (Size < 130)
                {
                    if (Size & 1)
                        Text[Length++] = L'\r';
                    Text[Length++] = L'\n';
                }
                for (k = 0; k < Lines; k++)
                {
                    Expected[AllLines] = Start + Breaks[k];
                    Ends[AllLines++] = Start + Breaks[k] + (k == Lines - 1 ? Length - Newline : 0);
                }
            }
            if (!Success || !GetBreaks(Text, Length, Widths[j], Breaks, &Lines))
                continue;
            ok(Lines == AllLines, "Text %d, width %d: %d lines, its paragraphs have %d\n",
               i, (INT)Widths[j], Lines, AllLines);
            for (k = 0; k < min(Lines, AllLines); k++)
                ok(Breaks[k] >= Expected[k] && Breaks[k] <= Ends[k],
                   "Text %d, width %d: line %d ends at %d, in its paragraph at %d to %d\n",
                   i, (INT)Widths[j], k, Breaks[k], Expected[k], Ends[k]);
        }
    }
}

static BOOL GetFirstBreak(PCWSTR Text, INT Length, REAL Width, INT *Fitted, RectF Edges[2])
{
    RectF Layout = { 0.0f, 0.0f, Width, 0.0f }, Bounds;
    GpRegion *Regions[2] = { NULL, NULL };
    CharacterRange Ranges[2];
    GpStatus Status;
    INT i, Lines;

    Status = GdipMeasureString(Graphics, L"x", 1, Font, &Layout, Format, &Bounds, NULL, NULL);
    ok(Status == Ok, "Measuring the line height returned %d\n", Status);
    if (Status != Ok)
        return FALSE;
    Layout.Height = Bounds.Height * 1.5f;
    Status = GdipMeasureString(Graphics, Text, Length, Font, &Layout, Format, &Bounds, Fitted, &Lines);
    ok(Status == Ok && Lines == 1 && *Fitted > 0 && *Fitted < Length,
       "One line of %d: status %d, %d fitted on %d lines\n", (INT)Width, Status, *Fitted, Lines);
    if (Status != Ok || Lines != 1 || *Fitted <= 0 || *Fitted >= Length)
        return FALSE;

    Ranges[0].First = *Fitted - 1;
    Ranges[1].First = *Fitted;
    while (Ranges[0].First > 0 && Text[Ranges[0].First] <= L' ')
        Ranges[0].First--;
    while (Ranges[1].First < Length - 1 && Text[Ranges[1].First] <= L' ')
        Ranges[1].First++;
    Ranges[0].Length = Ranges[1].Length = 1;

    for (i = 0; i < 2; i++)
    {
        Status = GdipCreateRegion(&Regions[i]);
        ok(Status == Ok, "GdipCreateRegion returned %d\n", Status);
        if (Status != Ok)
            goto Exit;
    }
    Status = GdipSetStringFormatMeasurableCharacterRanges(Format, 2, Ranges);
    ok(Status == Ok, "Setting the character ranges returned %d\n", Status);
    if (Status != Ok)
        goto Exit;
    Layout.Height = 10000.0f;
    Status = GdipMeasureCharacterRanges(Graphics, Text, Length, Font, &Layout, Format, 2, Regions);
    ok(Status == Ok, "GdipMeasureCharacterRanges returned %d\n", Status);
    for (i = 0; i < 2 && Status == Ok; i++)
    {
        Status = GdipGetRegionBounds(Regions[i], Graphics, &Edges[i]);
        ok(Status == Ok, "GdipGetRegionBounds returned %d\n", Status);
    }

Exit:
    for (i = 0; i < 2; i++)
        if (Regions[i])
            GdipDeleteRegion(Regions[i]);
    return Status == Ok;
}

static void TestBrackets(PWSTR Text)
{
    static const PCWSTR Fonts[] = { L"Cascadia Code", L"Segoe UI" };
    static const struct
    {
        PCWSTR Name;
        PCWSTR Start;
    } Tests[] =
    {
        { L"different lines", L"\x08a0 (\x08a1\x00e9 (ab cd) ef\n\x08a2) gh ij kl" },
        { L"the same line", L"\x08a0 (\x08a1) \x00e9 (ab cd) ef\n\x08a2 gh ij kl" },
    };
    static const WCHAR Filler[] = L" mnop qrst";
    INT i, j, Width, Length, Fitted, FarFitted;
    GpFontFamily *Family = NULL;
    GpStringFormat *OldFormat = Format, *NewFormat;
    GpFont *OldFont = Font, *NewFont;
    RectF Edges[2], FarEdges[2];
    GpStatus Status;

    for (i = 0; i < ARRAYSIZE(Fonts); i++)
        if (GdipCreateFontFamilyFromName(Fonts[i], NULL, &Family) == Ok)
            break;
    ok(i < ARRAYSIZE(Fonts), "No font has the characters\n");
    if (i == ARRAYSIZE(Fonts))
        return;
    Status = GdipCreateFont(Family, 16.0f, FontStyleRegular, UnitPixel, &NewFont);
    ok(Status == Ok, "GdipCreateFont returned %d\n", Status);
    if (Status != Ok)
    {
        GdipDeleteFontFamily(Family);
        return;
    }
    Status = GdipCloneStringFormat(OldFormat, &NewFormat);
    ok(Status == Ok, "GdipCloneStringFormat returned %d\n", Status);
    if (Status != Ok)
    {
        GdipDeleteFont(NewFont);
        GdipDeleteFontFamily(Family);
        return;
    }
    Font = NewFont;
    Format = NewFormat;
    trace("The brackets use %S\n", Fonts[i]);

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        lstrcpyW(Text, Tests[i].Start);
        for (Length = lstrlenW(Text), j = 0; Length < 160; j++)
            Text[Length++] = Filler[j % (ARRAYSIZE(Filler) - 1)];
        Text[Length] = L' ';
        Text[Length + 1] = L'\x05d0';

        for (Width = 20; Width <= 140; Width += 10)
        {
            if (!GetFirstBreak(Text, Length, (REAL)Width, &Fitted, Edges) ||
                !GetFirstBreak(Text, Length + 2, (REAL)Width, &FarFitted, FarEdges))
                continue;
            trace("Brackets on %S, width %d: %d fit, %.2f to %.2f at %.2f, then %.2f to %.2f at %.2f\n",
                  Tests[i].Name, Width, Fitted, Edges[0].X, Edges[0].X + Edges[0].Width, Edges[0].Y,
                  Edges[1].X, Edges[1].X + Edges[1].Width, Edges[1].Y);
            ok(Edges[0].Width > 0.0f && Edges[1].Width > 0.0f && Edges[1].Y > Edges[0].Y,
               "Brackets on %S, width %d: no letter on each side of the break\n", Tests[i].Name, Width);
            ok(Fitted == FarFitted, "Brackets on %S, width %d: %d fit, %d with a letter after the text\n",
               Tests[i].Name, Width, Fitted, FarFitted);
            for (j = 0; j < 2; j++)
                ok(Edges[j].X == FarEdges[j].X && Edges[j].Y == FarEdges[j].Y &&
                   Edges[j].Width == FarEdges[j].Width && Edges[j].Height == FarEdges[j].Height,
                   "Brackets on %S, width %d: the letter %s the break is at %.2f, %.2f and %.2f wide, "
                   "with a letter after the text at %.2f, %.2f and %.2f wide\n",
                   Tests[i].Name, Width, j ? "after" : "before", Edges[j].X, Edges[j].Y,
                   Edges[j].Width, FarEdges[j].X, FarEdges[j].Y, FarEdges[j].Width);
        }
    }

    Font = OldFont;
    Format = OldFormat;
    GdipDeleteStringFormat(NewFormat);
    GdipDeleteFont(NewFont);
    GdipDeleteFontFamily(Family);
}

static BOOL CreateObjects(HDC Dc, GpFontFamily **Family)
{
    GpStringFormat *Typographic;
    GpStatus Status;

    Status = GdipCreateFromHDC(Dc, &Graphics);
    ok(Status == Ok, "GdipCreateFromHDC returned %d\n", Status);
    if (Status != Ok)
        return FALSE;
    Status = GdipCreateFontFamilyFromName(L"Tahoma", NULL, Family);
    ok(Status == Ok, "GdipCreateFontFamilyFromName returned %d\n", Status);
    if (Status != Ok)
        return FALSE;
    Status = GdipCreateFont(*Family, 12.0f, FontStyleRegular, UnitPixel, &Font);
    ok(Status == Ok, "GdipCreateFont returned %d\n", Status);
    if (Status != Ok)
        return FALSE;
    Status = GdipStringFormatGetGenericTypographic(&Typographic);
    ok(Status == Ok, "GdipStringFormatGetGenericTypographic returned %d\n", Status);
    if (Status != Ok)
        return FALSE;
    Status = GdipCloneStringFormat(Typographic, &Format);
    ok(Status == Ok, "GdipCloneStringFormat returned %d\n", Status);
    return Status == Ok && SetFlags(0);
}

static void TestCountedWork(PWSTR Text)
{
    HMODULE Module = GetModuleHandleW(L"gdiplus.dll");
    INT Replaced;

    RealGetTextExtentExPoint = (PVOID)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "GetTextExtentExPointW");
    ok(Module && RealGetTextExtentExPoint, "GDI+ or GetTextExtentExPointW was not found\n");
    if (!Module || !RealGetTextExtentExPoint)
        return;

    Replaced = ReplaceImport(Module, RealGetTextExtentExPoint, CountTextExtentExPoint);
    if (!Replaced)
        skip("GDI+ does not import GetTextExtentExPointW, its work is not counted\n");
    TestWork(Text, Replaced != 0);
    if (Replaced)
        ok(ReplaceImport(Module, CountTextExtentExPoint, RealGetTextExtentExPoint) == Replaced,
           "The import was not restored\n");
}

START_TEST(LongText)
{
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    GpFontFamily *Family = NULL;
    GpStatus Status;
    ULONG_PTR Token;
    PWSTR Text;
    HDC Dc;

    Status = GdiplusStartup(&Token, &Input, NULL);
    ok(Status == Ok, "GdiplusStartup returned %d\n", Status);
    if (Status != Ok)
        return;

    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    Text = HeapAlloc(GetProcessHeap(), 0, LONG_LENGTH * sizeof(WCHAR));
    ok(Text != NULL, "The text could not be allocated\n");

    if (Dc && Text && CreateObjects(Dc, &Family))
    {
        TestLineLength(Text);
        TestParagraphs(Text);
        TestBrackets(Text);
        TestCountedWork(Text);
    }

    if (Format)
        GdipDeleteStringFormat(Format);
    if (Font)
        GdipDeleteFont(Font);
    if (Family)
        GdipDeleteFontFamily(Family);
    if (Graphics)
        GdipDeleteGraphics(Graphics);
    if (Text)
        HeapFree(GetProcessHeap(), 0, Text);
    if (Dc)
        DeleteDC(Dc);
    GdiplusShutdown(Token);
}
