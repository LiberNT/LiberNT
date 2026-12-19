/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how the package list fills each row with its progress
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <libernt/pkgqueue.h>

#define VIEW_WIDTH 400
#define VIEW_HEIGHT 400
#define PARENT_CLASS L"PkgqViewTestParent"
#define PARENT_BACK RGB(32, 32, 32)
#define MAX_ROWS 8

typedef struct _ROW_SPAN
{
    int Top;
    int Bottom;
} ROW_SPAN;

static HBRUSH ParentBrush;

static LRESULT CALLBACK
ParentProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_CTLCOLORSTATIC)
        return (LRESULT)ParentBrush;
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static DWORD
Pixel(const DWORD *Bits, int X, int Y)
{
    return Bits[Y * VIEW_WIDTH + X] & 0x00FFFFFF;
}

static DWORD
BackPixel(VOID)
{
    return (GetRValue(PARENT_BACK) << 16) | (GetGValue(PARENT_BACK) << 8) | GetBValue(PARENT_BACK);
}

/* Rows are the runs of non-background pixels down the list's left edge. */
static int
FindRows(const DWORD *Bits, ROW_SPAN *Rows, int MaxRows)
{
    int Count = 0, Y;
    BOOL Inside = FALSE;

    for (Y = 0; Y < VIEW_HEIGHT; Y++)
    {
        BOOL Row = Pixel(Bits, 1, Y) != BackPixel();

        if (Row && !Inside)
        {
            if (Count == MaxRows)
                return Count + 1;
            Rows[Count].Top = Y;
            Inside = TRUE;
        }
        else if (!Row && Inside)
        {
            Rows[Count++].Bottom = Y;
            Inside = FALSE;
        }
    }
    if (Inside)
        Rows[Count++].Bottom = VIEW_HEIGHT;
    return Count;
}

/* Whether the row holds other pixels than in an earlier drawing. */
static BOOL
RowChanged(const DWORD *Bits, const DWORD *Before, const ROW_SPAN *Row)
{
    SIZE_T First = (SIZE_T)Row->Top * VIEW_WIDTH;

    return memcmp(Bits + First, Before + First, (Row->Bottom - Row->Top) * VIEW_WIDTH * sizeof(*Bits)) != 0;
}

static VOID
Draw(HWND View, HDC Dc, DWORD *Bits)
{
    FillMemory(Bits, VIEW_WIDTH * VIEW_HEIGHT * sizeof(DWORD), 0xFF);
    SendMessageW(View, WM_PRINTCLIENT, (WPARAM)Dc, PRF_CLIENT);
    GdiFlush();
}

/* The first column, from the left, where the row's top line changes color; the width if it never does. */
static int
FillEnd(const DWORD *Bits, const ROW_SPAN *Row)
{
    DWORD First = Pixel(Bits, 1, Row->Top + 1);
    int X;

    for (X = 2; X < VIEW_WIDTH - 1; X++)
    {
        if (Pixel(Bits, X, Row->Top + 1) != First)
            return X;
    }
    return VIEW_WIDTH;
}

START_TEST(PkgqView)
{
    static PCWSTR Titles[] = { L"Installed", L"Installing", L"Downloading", L"Unknown size", L"Waiting" };
    PKGQ_VIEW_TEXT Text = { 0 };
    WNDCLASSW Class = { 0 };
    BITMAPINFO Info = { 0 };
    ROW_SPAN Rows[MAX_ROWS];
    RECT Area = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    HWND Parent, View;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    DWORD *Bits = NULL, *Before;
    HDC Dc;
    int Count, Item, End, Width;
    DWORD Base, Busy, Download;

    ParentBrush = CreateSolidBrush(PARENT_BACK);
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = PARENT_CLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    Parent = CreateWindowExW(0, PARENT_CLASS, NULL, WS_POPUP, 0, 0, VIEW_WIDTH, VIEW_HEIGHT, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Parent != NULL, "parent window: %lu\n", GetLastError());
    if (!Parent)
        return;
    View = PkgqViewCreate(Parent, 100, &Area, &Text, NULL);
    ok(View != NULL, "PkgqViewCreate failed: %lu\n", GetLastError());
    if (!View)
    {
        DestroyWindow(Parent);
        return;
    }
    for (Item = 0; Item < (int)ARRAYSIZE(Titles); Item++)
        ok(PkgqViewAddItem(View, Titles[Item]) == Item, "item %d was not added\n", Item);
    PkgqViewSetState(View, 0, PkgqInstalled, (ULONG)-1, NULL);
    PkgqViewSetState(View, 1, PkgqInstalling, (ULONG)-1, NULL);
    PkgqViewSetState(View, 2, PkgqDownloading, 25, NULL);
    PkgqViewSetState(View, 3, PkgqDownloading, (ULONG)-1, NULL);

    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = VIEW_WIDTH;
    Info.bmiHeader.biHeight = -VIEW_HEIGHT;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(Bitmap != NULL && Bits != NULL, "CreateDIBSection failed\n");
    if (!Bitmap || !Bits)
    {
        DeleteDC(Dc);
        DestroyWindow(Parent);
        return;
    }
    Old = SelectObject(Dc, Bitmap);
    Draw(View, Dc, Bits);

    Width = VIEW_WIDTH;
    {
        RECT Client;

        GetClientRect(View, &Client);
        Width = Client.right;
    }
    ok(Pixel(Bits, 1, 1) == BackPixel(), "the summary is not on the parent's background (%06lx)\n",
       Pixel(Bits, 1, 1));
    Count = FindRows(Bits, Rows, MAX_ROWS);
    ok(Count == (int)ARRAYSIZE(Titles), "%d rows drawn, expected %u\n", Count, (UINT)ARRAYSIZE(Titles));
    if (Count == (int)ARRAYSIZE(Titles))
    {
        Base = Pixel(Bits, 1, Rows[0].Top + 1);
        Busy = Pixel(Bits, 1, Rows[1].Top + 1);
        Download = Pixel(Bits, 1, Rows[2].Top + 1);
        ok(Base != BackPixel(), "an installed row is not filled\n");
        ok(Busy != Base, "an installing row has the idle row color %06lx\n", Busy);
        ok(Download != Base && Download != Busy, "a download fill %06lx is not its own color\n", Download);
        ok(Pixel(Bits, 1, Rows[4].Top + 1) == Base, "a waiting row is %06lx, not %06lx\n",
           Pixel(Bits, 1, Rows[4].Top + 1), Base);
        ok(Pixel(Bits, 1, Rows[3].Top + 1) == Busy, "a download of unknown size is %06lx, not %06lx\n",
           Pixel(Bits, 1, Rows[3].Top + 1), Busy);

        ok(FillEnd(Bits, &Rows[0]) >= Width, "an installed row changes color at %d\n", FillEnd(Bits, &Rows[0]));
        ok(FillEnd(Bits, &Rows[1]) >= Width, "an installing row changes color at %d\n", FillEnd(Bits, &Rows[1]));
        ok(FillEnd(Bits, &Rows[3]) >= Width, "an unknown download changes color at %d\n", FillEnd(Bits, &Rows[3]));
        End = FillEnd(Bits, &Rows[2]);
        ok(End >= Width / 4 - 1 && End <= Width / 4 + 1, "a 25%% download fills to %d of %d\n", End, Width);
        if (End < Width)
            ok(Pixel(Bits, End, Rows[2].Top + 1) == Base, "a download row past its fill is %06lx, not %06lx\n",
               Pixel(Bits, End, Rows[2].Top + 1), Base);
        for (Item = 0; Item < Count; Item++)
        {
            ok(Rows[Item].Bottom - Rows[Item].Top == Rows[0].Bottom - Rows[0].Top, "row %d is %d high, row 0 %d\n",
               Item, Rows[Item].Bottom - Rows[Item].Top, Rows[0].Bottom - Rows[0].Top);
        }

        Before = HeapAlloc(GetProcessHeap(), 0, VIEW_WIDTH * VIEW_HEIGHT * sizeof(*Before));
        ok(Before != NULL, "no memory\n");
        if (Before)
        {
            CopyMemory(Before, Bits, VIEW_WIDTH * VIEW_HEIGHT * sizeof(*Before));
            PkgqViewSetTitle(View, 4, L"Another title");
            Draw(View, Dc, Bits);
            for (Item = 0; Item < Count; Item++)
                ok(RowChanged(Bits, Before, &Rows[Item]) == (Item == 4), "row %d after the title of row 4\n", Item);
            PkgqViewSetTitle(View, 4, Titles[4]);
            Draw(View, Dc, Bits);
            ok(!RowChanged(Bits, Before, &Rows[4]), "row 4 differs with its first title\n");
            HeapFree(GetProcessHeap(), 0, Before);
        }
    }

    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    DestroyWindow(Parent);
    UnregisterClassW(PARENT_CLASS, GetModuleHandleW(NULL));
    DeleteObject(ParentBrush);
}
