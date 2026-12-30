/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the clip region of buffered painting
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include <apitest.h>

#include <wingdi.h>
#include <winuser.h>
#include <uxtheme.h>

#define NO_PARAMS 0xFFFFFFFF

static const RECT Target = { 10, 10, 120, 90 };
static const RECT Child = { 40, 30, 90, 70 };
static const DWORD Flags[] = { NO_PARAMS, 0, BPPF_ERASE, BPPF_NOCLIP, BPPF_NONCLIENT, BPPF_NOCLIP | BPPF_NONCLIENT };

static VOID
TestClip(_In_ PCSTR Name, _In_ HDC TargetDc, _In_opt_ HRGN Client, _In_opt_ HRGN NonClient)
{
    BP_PAINTPARAMS Params = { sizeof(Params) };
    HRGN Region = CreateRectRgn(0, 0, 0, 0), Expected;
    HPAINTBUFFER Buffer;
    RGBQUAD *Bits;
    POINT Point;
    HRESULT Result;
    UINT i, Wrong;
    INT Clipped, Stride;
    BOOL Drawn;
    HDC Dc;

    for (i = 0; i < _countof(Flags); i++)
    {
        Expected = Flags[i] == NO_PARAMS ? Client : (Flags[i] & BPPF_NOCLIP) ? NULL :
                   (Flags[i] & BPPF_NONCLIENT) ? NonClient : Client;
        Params.dwFlags = Flags[i];
        Dc = NULL;
        Buffer = BeginBufferedPaint(TargetDc, &Target, BPBF_TOPDOWNDIB, Flags[i] == NO_PARAMS ? NULL : &Params, &Dc);
        ok(Buffer != NULL && Dc != NULL, "%s, flags %#lx: no buffer\n", Name, Flags[i]);
        if (Buffer == NULL || Dc == NULL)
            continue;

        Clipped = GetClipRgn(Dc, Region);
        ok(Clipped == (Expected != NULL), "%s, flags %#lx: GetClipRgn returned %d\n", Name, Flags[i], Clipped);
        if (Expected != NULL && Clipped == 1)
        {
            OffsetRgn(Region, Target.left, Target.top);
            ok(EqualRgn(Region, Expected), "%s, flags %#lx: wrong clip region\n", Name, Flags[i]);
        }

        Result = GetBufferedPaintBits(Buffer, &Bits, &Stride);
        ok(Result == S_OK, "%s, flags %#lx: GetBufferedPaintBits returned %#lx\n", Name, Flags[i], Result);
        if (Result == S_OK)
        {
            for (Point.y = 0; Point.y < Target.bottom - Target.top; Point.y++)
                ZeroMemory(Bits + Point.y * Stride, (Target.right - Target.left) * sizeof(*Bits));
            FillRect(Dc, &Target, GetStockObject(WHITE_BRUSH));
            GdiFlush();
            Wrong = 0;
            for (Point.y = Target.top; Point.y < Target.bottom; Point.y++)
            {
                for (Point.x = Target.left; Point.x < Target.right; Point.x++)
                {
                    Drawn = Bits[(Point.y - Target.top) * Stride + Point.x - Target.left].rgbRed != 0;
                    Wrong += Drawn != (Expected == NULL || PtInRegion(Expected, Point.x, Point.y));
                }
            }
            ok(Wrong == 0, "%s, flags %#lx: %u wrong pixels\n", Name, Flags[i], Wrong);
        }
        EndBufferedPaint(Buffer, FALSE);
    }
    DeleteObject(Region);
}

static VOID
TestWindow(_In_ HWND Window)
{
    HRGN Client, NonClient, Part, Update;
    POINT Origin = { 0, 0 };
    RECT Rect, Frame;
    PAINTSTRUCT Paint;
    INT x, y;
    HDC Dc;

    GetClientRect(Window, &Rect);
    GetWindowRect(Window, &Frame);
    ClientToScreen(Window, &Origin);
    x = Origin.x - Frame.left;
    y = Origin.y - Frame.top;

    Client = CreateRectRgnIndirect(&Rect);
    Part = CreateRectRgnIndirect(&Child);
    CombineRgn(Client, Client, Part, RGN_DIFF);
    NonClient = CreateRectRgn(0, 0, 0, 0);
    CombineRgn(NonClient, Client, NULL, RGN_COPY);
    OffsetRgn(NonClient, x, y);

    Dc = GetDC(Window);
    TestClip("client", Dc, Client, NonClient);

    IntersectClipRect(Dc, 15, 15, 55, 60);
    TestClip("clipped client", Dc, Client, NonClient);

    SetViewportOrgEx(Dc, 5, 7, NULL);
    OffsetRgn(Client, -5, -7);
    OffsetRgn(NonClient, -5, -7);
    TestClip("moved client", Dc, Client, NonClient);
    OffsetRgn(Client, 5, 7);
    OffsetRgn(NonClient, 5, 7);
    SetViewportOrgEx(Dc, 0, 0, NULL);
    SelectClipRgn(Dc, NULL);

    SetLayout(Dc, LAYOUT_RTL);
    TestClip("mirrored client", Dc, NULL, NULL);
    ReleaseDC(Window, Dc);

    Update = CreateRectRgn(5, 5, 25, 25);
    SetRectRgn(Part, 95, 60, 115, 80);
    CombineRgn(Update, Update, Part, RGN_OR);
    ValidateRect(Window, NULL);
    InvalidateRgn(Window, Update, FALSE);
    Dc = BeginPaint(Window, &Paint);
    /* the system can invalidate more of the window before BeginPaint */
    ok_int(GetRandomRgn(Dc, Update, SYSRGN), 1);
    OffsetRgn(Update, -Origin.x, -Origin.y);
    CombineRgn(NonClient, Update, NULL, RGN_COPY);
    OffsetRgn(NonClient, x, y);
    TestClip("update region", Dc, Update, NonClient);
    EndPaint(Window, &Paint);

    Dc = GetWindowDC(Window);
    SetRectRgn(NonClient, 0, 0, Frame.right - Frame.left, Frame.bottom - Frame.top);
    CombineRgn(Client, NonClient, NULL, RGN_COPY);
    OffsetRgn(Client, -x, -y);
    TestClip("window", Dc, Client, NonClient);
    ReleaseDC(Window, Dc);

    DeleteObject(Update);
    DeleteObject(Part);
    DeleteObject(NonClient);
    DeleteObject(Client);
}

static VOID
TestMemory(VOID)
{
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateBitmap(200, 150, 1, 32, NULL);
    HGDIOBJ Old = SelectObject(Dc, Bitmap);

    TestClip("memory", Dc, NULL, NULL);
    IntersectClipRect(Dc, 15, 15, 55, 60);
    TestClip("clipped memory", Dc, NULL, NULL);
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

START_TEST(BufferedPaintClip)
{
    HINSTANCE Instance = GetModuleHandleW(NULL);
    WNDCLASSW Class = { 0, DefWindowProcW, 0, 0, Instance, NULL, NULL, NULL, NULL, L"BufferedPaintClip" };
    HWND Window;

    BufferedPaintInit();
    TestMemory();

    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, Class.lpszClassName, L"", WS_CAPTION | WS_CLIPCHILDREN,
                             100, 100, 240, 200, NULL, NULL, Instance, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Window != NULL)
    {
        CreateWindowExW(0, Class.lpszClassName, L"", WS_CHILD | WS_VISIBLE, Child.left, Child.top,
                        Child.right - Child.left, Child.bottom - Child.top, Window, NULL, Instance, NULL);
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        UpdateWindow(Window);
        TestWindow(Window);
        DestroyWindow(Window);
    }
    UnregisterClassW(Class.lpszClassName, Instance);
    BufferedPaintUnInit();
}
