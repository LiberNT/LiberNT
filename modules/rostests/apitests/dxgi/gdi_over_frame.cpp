/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which pixels of a presented frame GDI drawing covers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <dwmapi.h>

typedef HRESULT (WINAPI *PFN_FLUSH)(void);
typedef HRESULT (WINAPI *PFN_SET_ATTRIBUTE)(HWND, DWORD, const void *, DWORD);
typedef HRESULT (WINAPI *PFN_CREATE_COMPOSITION)(IDXGIDevice *, REFIID, void **);
typedef BOOL (WINAPI *PFN_ALPHA_BLEND)(HDC, int, int, int, int, HDC, int, int, int, int, BLENDFUNCTION);

static const COLORREF Red = RGB(255, 0, 0), Green = RGB(0, 255, 0), Blue = RGB(0, 0, 255), White = RGB(255, 255, 255);
static const POINT Points[] = {{10, 10}, {60, 60}, {75, 75}, {90, 60}, {60, 90}, {120, 75}, {150, 150}, {190, 140}};

static PFN_FLUSH Flush;
static PFN_SET_ATTRIBUTE SetAttribute;
static PFN_ALPHA_BLEND Blend;
static PFN_CREATE_COMPOSITION CreateComposition;
static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static IDXGIFactory2 *Factory;
static IDXGISwapChain1 *Chain;
static HWND Top, Window;
static BOOL Flip, PaintRed, KeepBackground, IsLiberNT;

static void FillRed(HDC Dc, int Left, int Top, int Right, int Bottom)
{
    const RECT Rect = {Left, Top, Right, Bottom};
    HBRUSH Brush = CreateSolidBrush(Red);

    FillRect(Dc, &Rect, Brush);
    DeleteObject(Brush);
}

static LRESULT CALLBACK WindowProc(HWND Handle, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_ERASEBKGND && KeepBackground)
        return 1;
    if (Message == WM_PAINT && PaintRed)
    {
        PAINTSTRUCT Paint;

        FillRed(BeginPaint(Handle, &Paint), 50, 50, 100, 100);
        EndPaint(Handle, &Paint);
        return 0;
    }
    return DefWindowProcW(Handle, Message, WParam, LParam);
}

static void Settle(void)
{
    MSG Message;

    GdiFlush();
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    for (int Index = 0; Index < 3; ++Index)
        Flush();
}

static void Present(COLORREF Color)
{
    const float Values[4] = {GetRValue(Color) / 255.0f, GetGValue(Color) / 255.0f, GetBValue(Color) / 255.0f, 1.0f};
    ID3D11RenderTargetView *View = NULL;
    ID3D11Texture2D *Buffer = NULL;
    HRESULT Hr = Chain->GetBuffer(0, IID_PPV_ARGS(&Buffer));

    if (SUCCEEDED(Hr))
        Hr = Device->CreateRenderTargetView(Buffer, NULL, &View);
    if (SUCCEEDED(Hr))
    {
        Context->ClearRenderTargetView(View, Values);
        Hr = Chain->Present(0, 0);
        View->Release();
    }
    if (Buffer)
        Buffer->Release();
    ok(Hr == S_OK, "Present returned %#lx\n", Hr);
}

static void CheckColors(const char *Name, const COLORREF *Expected)
{
    POINT Origin = {0, 0};
    HDC Screen, Dc;

    Settle();
    Screen = GetDC(NULL);
    Dc = GetDC(Window);
    ClientToScreen(Window, &Origin);
    for (UINT Index = 0; Index < ARRAYSIZE(Points); ++Index)
    {
        const COLORREF Wanted = Flip ? Green : Expected[Index];
        const COLORREF Color = GetPixel(Screen, Origin.x + Points[Index].x, Origin.y + Points[Index].y);

        ok(Color == Wanted, "%s: the screen shows %06lx at %ld,%ld, expected %06lx\n", Name, Color,
           Points[Index].x, Points[Index].y, Wanted);
        if (!Flip)
        {
            const COLORREF Read = GetPixel(Dc, Points[Index].x, Points[Index].y);

            ok(Read == Wanted, "%s: the window DC gives %06lx at %ld,%ld, expected %06lx\n", Name, Read,
               Points[Index].x, Points[Index].y, Wanted);
        }
    }
    ReleaseDC(Window, Dc);
    ReleaseDC(NULL, Screen);
}

/* One letter per point: G is the frame, the others are the colors GDI drew */
static void Check(const char *Name, const char *Letters)
{
    COLORREF Expected[ARRAYSIZE(Points)];

    for (UINT Index = 0; Index < ARRAYSIZE(Points); ++Index)
    {
        switch (Letters[Index])
        {
            case 'R': Expected[Index] = Red; break;
            case 'B': Expected[Index] = Blue; break;
            case 'W': Expected[Index] = White; break;
            case 'M': Expected[Index] = Red | Blue; break;
            default: Expected[Index] = Green; break;
        }
    }
    CheckColors(Name, Expected);
}

static void Restore(void)
{
    Present(Green);
    Settle();
}

static void TestDrawing(void)
{
    HDC Dc = GetDC(Window), Memory = CreateCompatibleDC(Dc);
    HBITMAP Bitmap = CreateCompatibleBitmap(Dc, 50, 50);
    HGDIOBJ OldBitmap = SelectObject(Memory, Bitmap), OldPen;
    HPEN Pen = CreatePen(PS_SOLID, 1, Red);
    HRGN Region = CreateRectRgn(70, 70, 80, 80);
    BLENDFUNCTION Function = {AC_SRC_OVER, 0, 0, 0};
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), 1, 1, 1, 32, BI_RGB}};
    const DWORD Pixel = 0xff0000;
    HDC Frame;

    FillRed(Memory, 0, 0, 50, 50);
    Restore();
    Check("frame", "GGGGGGGG");
    FillRed(Dc, 50, 50, 100, 100);
    Check("FillRect", "GRRRRGGG");
    Restore();
    Check("present after FillRect", "GGGGGGGG");
    SetPixel(Dc, 75, 75, Red);
    Check("SetPixel", "GGRGGGGG");
    Restore();
    OldPen = SelectObject(Dc, Pen);
    MoveToEx(Dc, 50, 50, NULL);
    LineTo(Dc, 100, 100);
    Check("LineTo", "GRRGGGGG");
    Restore();
    Ellipse(Dc, 40, 40, 110, 110);
    Check("Ellipse", "GWWWWGGG");
    Restore();
    SelectObject(Dc, OldPen);
    SetTextColor(Dc, Red);
    SetBkMode(Dc, TRANSPARENT);
    ExtTextOutW(Dc, 50, 50, 0, NULL, L"     ", 5, NULL);
    Check("transparent text without ink", "GGGGGGGG");
    Restore();
    SetBkColor(Dc, Red);
    {
        const RECT Rect = {50, 50, 100, 100};

        ExtTextOutW(Dc, 50, 50, ETO_OPAQUE, &Rect, L"", 0, NULL);
    }
    Check("opaque ExtTextOut", "GRRRRGGG");
    Restore();
    BitBlt(Dc, 50, 50, 50, 50, Memory, 0, 0, SRCCOPY);
    Check("BitBlt", "GRRRRGGG");
    Restore();
    StretchBlt(Dc, 50, 50, 50, 50, Memory, 0, 0, 10, 10, SRCCOPY);
    Check("StretchBlt", "GRRRRGGG");
    Restore();
    StretchDIBits(Dc, 50, 50, 50, 50, 0, 0, 1, 1, &Pixel, &Info, DIB_RGB_COLORS, SRCCOPY);
    Check("StretchDIBits", "GRRRRGGG");
    Restore();
    Blend(Dc, 50, 50, 50, 50, Memory, 0, 0, 50, 50, Function);
    Check("AlphaBlend with alpha 0", "GGGGGGGG");
    Restore();
    Function.SourceConstantAlpha = 255;
    Blend(Dc, 50, 50, 50, 50, Memory, 0, 0, 50, 50, Function);
    Check("AlphaBlend with alpha 255", "GRRRRGGG");
    Restore();
    PatBlt(Dc, 50, 50, 50, 50, DSTINVERT);
    Check("DSTINVERT", "GMMMMGGG");
    Restore();
    SelectClipRgn(Dc, Region);
    FillRed(Dc, 50, 50, 100, 100);
    SelectClipRgn(Dc, NULL);
    Check("FillRect with a clip region", "GGRGGGGG");
    Restore();
    FillRed(Dc, -50, -50, -10, -10);
    Check("FillRect outside of the client area", "GGGGGGGG");
    Restore();
    Frame = GetWindowDC(Top);
    FillRed(Frame, 60, 0, 70, 5);
    ReleaseDC(Top, Frame);
    if (GetWindowLongW(Top, GWL_STYLE) & WS_CAPTION)
        Check("drawing in the caption", "GGGGGGGG");
    Restore();
    FillRed(Dc, 50, 50, 100, 100);
    Present(Blue);
    if (Flip)
        Present(Green);
    FillRed(Dc, 140, 140, 200, 200);
    Check("drawing before and after a present", "BBBBBBRR");
    Restore();
    SelectObject(Memory, OldBitmap);
    DeleteObject(Region);
    DeleteObject(Pen);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(Window, Dc);
}

static void TestPainting(void)
{
    const RECT Corner = {0, 0, 75, 75};
    HWND Child;

    InvalidateRect(Window, NULL, FALSE);
    UpdateWindow(Window);
    Check("empty WM_PAINT", "GGGGGGGG");
    Restore();
    InvalidateRect(Window, NULL, TRUE);
    UpdateWindow(Window);
    Check("WM_ERASEBKGND without drawing", "GGGGGGGG");
    Restore();
    KeepBackground = FALSE;
    InvalidateRect(Window, NULL, TRUE);
    UpdateWindow(Window);
    KeepBackground = TRUE;
    Check("WM_ERASEBKGND with a white brush", "WWWWWWWW");
    Restore();
    PaintRed = TRUE;
    InvalidateRect(Window, &Corner, FALSE);
    UpdateWindow(Window);
    PaintRed = FALSE;
    Check("WM_PAINT with a small update area", "GRGGGGGG");
    Restore();
    if (Flip)
        return;
    Child = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_WHITERECT, 50, 50, 50, 50, Window, NULL, NULL, NULL);
    UpdateWindow(Child);
    Check("child window", "GWWWWGGG");
    DestroyWindow(Child);
    Settle();
    Restore();
}

static UINT PrintTop(DWORD *Pixels, UINT Width, UINT Height)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), static_cast<LONG>(Width), -static_cast<LONG>(Height), 1, 32, BI_RGB}};
    HDC Memory = CreateCompatibleDC(NULL);
    void *Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    const BOOL Printed = PrintWindow(Top, Memory, 2 /* PW_RENDERFULLCONTENT */);

    GdiFlush();
    if (Bits)
        CopyMemory(Pixels, Bits, Width * Height * sizeof(DWORD));
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    return Printed && Bits;
}

/* A print shows the drawing, and what DWM draws around and above the frame stays in it */
static void TestPrinting(void)
{
    IDXGISwapChain1 *WindowChain = Chain, *Content = NULL;
    IDCompositionDevice *Composition = NULL;
    IDCompositionTarget *Target = NULL;
    IDCompositionVisual *Visual = NULL;
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGIDevice *DxgiDevice = NULL;
    HDC Dc = GetDC(Window);
    DWORD *Before, *After;
    UINT Width, Height, Wrong = 0, Other = 0;
    POINT Origin = {0, 0};
    RECT Rect;

    Desc.Width = Desc.Height = 30;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    Desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    ok(Factory->CreateSwapChainForComposition(Device, &Desc, NULL, &Content) == S_OK, "CreateSwapChainForComposition failed\n");
    Device->QueryInterface(IID_PPV_ARGS(&DxgiDevice));
    if (CreateComposition && DxgiDevice)
        CreateComposition(DxgiDevice, IID_IDCompositionDevice, reinterpret_cast<void **>(&Composition));
    ok(Composition != NULL, "DCompositionCreateDevice failed\n");
    if (Content && Composition)
    {
        ok(Composition->CreateTargetForHwnd(Window, TRUE, &Target) == S_OK, "CreateTargetForHwnd failed\n");
        ok(Composition->CreateVisual(&Visual) == S_OK, "CreateVisual failed\n");
        ok(Visual->SetOffsetX(110.0f) == S_OK && Visual->SetOffsetY(10.0f) == S_OK, "The visual cannot be moved\n");
        ok(Visual->SetContent(Content) == S_OK, "SetContent failed\n");
        ok(Target->SetRoot(Visual) == S_OK, "SetRoot failed\n");
        ok(Composition->Commit() == S_OK, "Commit failed\n");
        Chain = Content;
        Present(Blue);
        Chain = WindowChain;
        ok(Composition->WaitForCommitCompletion() == S_OK, "WaitForCommitCompletion failed\n");
    }
    GetWindowRect(Top, &Rect);
    ClientToScreen(Window, &Origin);
    Origin.x -= Rect.left;
    Origin.y -= Rect.top;
    Width = Rect.right - Rect.left;
    Height = Rect.bottom - Rect.top;
    Before = static_cast<DWORD *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Width * Height * sizeof(DWORD)));
    After = static_cast<DWORD *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Width * Height * sizeof(DWORD)));
    if (Before && After)
    {
        Restore();
        ok(PrintTop(Before, Width, Height), "PrintWindow failed before the drawing\n");
        ok((Before[(Origin.y + 25) * Width + Origin.x + 125] & 0xffffff) == 0x0000ff, "The print misses the visual\n");
        FillRed(Dc, 50, 50, 100, 100);
        Check("FillRect before a print", "GRRRRGGG");
        ok(PrintTop(After, Width, Height), "PrintWindow failed after the drawing\n");
        for (UINT Y = 0; Y < Height; ++Y)
        {
            for (UINT X = 0; X < Width; ++X)
            {
                const LONG Left = static_cast<LONG>(X) - Origin.x, Above = static_cast<LONG>(Y) - Origin.y;
                const DWORD Color = After[Y * Width + X] & 0xffffff;

                if (Left >= 50 && Left < 100 && Above >= 50 && Above < 100)
                    Wrong += Color != 0xff0000;
                else
                    Other += Color != (Before[Y * Width + X] & 0xffffff);
            }
        }
        ok(Wrong == 0, "The print misses %u pixels of the drawing\n", Wrong);
        ok(Other == 0, "The drawing changed %u other pixels of the print\n", Other);
        Restore();
    }
    HeapFree(GetProcessHeap(), 0, Before);
    HeapFree(GetProcessHeap(), 0, After);
    if (Visual)
        Visual->Release();
    if (Target)
        Target->Release();
    if (Composition)
    {
        Composition->Commit();
        Composition->Release();
    }
    if (DxgiDevice)
        DxgiDevice->Release();
    if (Content)
        Content->Release();
    Settle();
    ReleaseDC(Window, Dc);
}

/* LiberNT marks a window whose next frames are drawn with GDI. Windows 11 has no such mark. */
static void CheckMark(const char *Name, BOOL Expected)
{
    BOOL Marked;

    GdiFlush();
    Marked = GetPropW(Window, L"LiberNT.Dwm.DirectPresent") != NULL;
    ok(Marked == (Expected && IsLiberNT), "%s: the window is %smarked\n", Name, Marked ? "" : "not ");
}

static void Presents(UINT Count)
{
    while (Count--)
        Present(Green);
}

static void TestSwitching(void)
{
    HDC Dc = GetDC(Window), Memory = CreateCompatibleDC(Dc), Screen, Frame;
    HBITMAP Bitmap = CreateCompatibleBitmap(Dc, 50, 50);
    HGDIOBJ OldBitmap = SelectObject(Memory, Bitmap);
    SCROLLINFO Scroll = {sizeof(Scroll), SIF_ALL, 0, 100, 10, 5, 0};
    POINT Origin = {0, 0};
    HWND Overlay;
    RECT Rect;

    Presents(150);
    Settle();
    CheckMark("presents", FALSE);
    Check("presents", "GGGGGGGG");
    InvalidateRect(Window, NULL, TRUE);
    UpdateWindow(Window);
    CheckMark("empty WM_PAINT", FALSE);
    BitBlt(Memory, 0, 0, 50, 50, Dc, 50, 50, SRCCOPY);
    CheckMark("BitBlt from the window", FALSE);
    SetWindowTextW(Top, L"text");
    SendMessageW(Top, WM_NCPAINT, 1, 0);
    SendMessageW(Top, WM_NCACTIVATE, FALSE, 0);
    SendMessageW(Top, WM_NCACTIVATE, TRUE, 0);
    SendMessageW(Window, WM_SETCURSOR, reinterpret_cast<WPARAM>(Window), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
    Settle();
    CheckMark("DefWindowProc", FALSE);
    if (GetWindowLongW(Top, GWL_STYLE) & WS_CAPTION)
    {
        Frame = GetWindowDC(Top);
        FillRed(Frame, 60, 0, 70, 5);
        ReleaseDC(Top, Frame);
        CheckMark("drawing in the caption", FALSE);
    }
    FillRed(Dc, -50, -50, -10, -10);
    CheckMark("FillRect outside of the client area", FALSE);
    ClientToScreen(Window, &Origin);
    Overlay = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP | SS_WHITERECT,
                              Origin.x + 50, Origin.y + 50, 50, 50, NULL, NULL, NULL, NULL);
    ShowWindow(Overlay, SW_SHOWNOACTIVATE);
    UpdateWindow(Overlay);
    Settle();
    CheckMark("another window above", FALSE);
    DestroyWindow(Overlay);
    Settle();
    Screen = GetDC(NULL);
    GetPixel(Screen, Origin.x + 10, Origin.y + 10);
    BitBlt(Memory, 0, 0, 50, 50, Screen, Origin.x, Origin.y, SRCCOPY);
    ReleaseDC(NULL, Screen);
    CheckMark("screen capture", FALSE);
    GetWindowRect(Top, &Rect);
    SetWindowPos(Top, NULL, Rect.left + 10, Rect.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Settle();
    CheckMark("move", FALSE);
    SetWindowPos(Top, NULL, Rect.left, Rect.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Restore();
    if (Window == Top && (GetWindowLongW(Top, GWL_STYLE) & WS_CAPTION))
    {
        SetScrollInfo(Window, SB_VERT, &Scroll, TRUE);
        Settle();
        Scroll.nPos = 50;
        SetScrollInfo(Window, SB_VERT, &Scroll, TRUE);
        Settle();
        CheckMark("scroll bar", FALSE);
        ShowScrollBar(Window, SB_VERT, FALSE);
        Settle();
    }
    if (Window == Top)
    {
        SetWindowPos(Top, NULL, 0, 0, Rect.right - Rect.left - 40, Rect.bottom - Rect.top - 40,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        Settle();
        CheckMark("smaller window", FALSE);
        SetWindowPos(Top, NULL, 0, 0, Rect.right - Rect.left, Rect.bottom - Rect.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        Settle();
        CheckMark("larger window", FALSE);
    }
    Restore();

    KeepBackground = FALSE;
    InvalidateRect(Window, NULL, TRUE);
    UpdateWindow(Window);
    KeepBackground = TRUE;
    CheckMark("WM_ERASEBKGND with a white brush", !Flip);
    Presents(7);
    Check("7 presents after WM_ERASEBKGND", "GGGGGGGG");
    CheckMark("7 presents after WM_ERASEBKGND", !Flip);
    Present(Green);
    CheckMark("8 presents after WM_ERASEBKGND", FALSE);
    Check("8 presents after WM_ERASEBKGND", "GGGGGGGG");
    Presents(20);
    KeepBackground = FALSE;
    InvalidateRect(Window, NULL, TRUE);
    UpdateWindow(Window);
    KeepBackground = TRUE;
    Presents(8);
    CheckMark("8 presents after the second WM_ERASEBKGND", FALSE);

    for (UINT Index = 0; Index < 12; ++Index)
    {
        Present(Index & 1 ? Blue : Green);
        FillRed(Dc, 50, 50, 100, 100);
        CheckMark("FillRect after each present", !Flip);
    }
    if (!Flip)
        Check("FillRect after each present", "BRRRRBBB");
    Presents(50);
    CheckMark("50 presents after repeated drawing", !Flip);
    Check("50 presents after repeated drawing", "GGGGGGGG");
    FillRed(Dc, 50, 50, 100, 100);
    Check("FillRect after 50 presents", "GRRRRGGG");
    Presents(127);
    CheckMark("127 presents without drawing", !Flip);
    Present(Blue);
    CheckMark("128 presents without drawing", FALSE);
    if (!Flip)
        Check("128 presents without drawing", "BBBBBBBB");
    Restore();
    Check("129 presents without drawing", "GGGGGGGG");

    if (Window == Top)
    {
        FillRed(Dc, 50, 50, 100, 100);
        CheckMark("FillRect before the protection", !Flip);
        Check("FillRect before the protection", "GRRRRGGG");
        ok(SetWindowDisplayAffinity(Top, WDA_MONITOR), "SetWindowDisplayAffinity failed with %lu\n", GetLastError());
        Present(Green);
        CheckMark("present of a protected window", FALSE);
        Settle();
        Screen = GetDC(NULL);
        for (UINT Index = 0; Index < ARRAYSIZE(Points); ++Index)
        {
            const COLORREF Color = GetPixel(Screen, Origin.x + Points[Index].x, Origin.y + Points[Index].y);

            ok(Color == 0, "protected window: the screen gives %06lx at %ld,%ld\n", Color, Points[Index].x, Points[Index].y);
        }
        ReleaseDC(NULL, Screen);
        ok(SetWindowDisplayAffinity(Top, WDA_NONE), "SetWindowDisplayAffinity failed with %lu\n", GetLastError());
        Restore();
        Check("after the protection", "GGGGGGGG");
    }
    SelectObject(Memory, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(Window, Dc);
}

static void TestKind(const char *Name, DWORD ExStyle, DWORD Style, BOOL IsChild, DXGI_SWAP_EFFECT Effect)
{
    const BOOL NoTransition = TRUE;
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    HRESULT Hr;

    trace("%s\n", Name);
    Flip = Effect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    KeepBackground = FALSE;
    Top = CreateWindowExW(ExStyle | WS_EX_TOPMOST, L"GdiOverFrame", L"", Style, 100, 100, 300, 300, NULL, NULL, NULL, NULL);
    SetAttribute(Top, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    if (ExStyle & WS_EX_LAYERED)
        SetLayeredWindowAttributes(Top, 0, 255, LWA_ALPHA);
    ShowWindow(Top, SW_SHOW);
    Window = Top;
    if (IsChild)
        Window = CreateWindowExW(0, L"GdiOverFrame", L"", WS_CHILD | WS_VISIBLE, 20, 20, 220, 200, Top, NULL, NULL, NULL);
    UpdateWindow(Top);
    UpdateWindow(Window);
    Settle();
    KeepBackground = TRUE;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.BufferCount = Flip ? 2 : 1;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.SwapEffect = Effect;
    Hr = Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Chain);
    ok(Hr == S_OK, "%s: CreateSwapChainForHwnd returned %#lx\n", Name, Hr);
    if (Chain)
    {
        TestDrawing();
        TestPainting();
        if (Window == Top && !Flip)
            TestPrinting();
        TestSwitching();
        Chain->Release();
        Chain = NULL;
        Context->ClearState();
        Context->Flush();
    }
    DestroyWindow(Top);
    Settle();
}

/* A window whose drawing covered its frame gets a parent, and shows its next frame there */
static void TestParentAfterDrawing(void)
{
    const BOOL NoTransition = TRUE;
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    HWND Parent;
    HRESULT Hr;
    HDC Dc;

    trace("window that gets a parent after GDI drawing\n");
    Flip = FALSE;
    KeepBackground = TRUE;
    Parent = CreateWindowExW(WS_EX_TOPMOST, L"GdiOverFrame", L"", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             100, 100, 300, 300, NULL, NULL, NULL, NULL);
    Top = Window = CreateWindowExW(WS_EX_TOPMOST, L"GdiOverFrame", L"", WS_POPUP, 420, 100, 200, 200, NULL, NULL, NULL, NULL);
    SetAttribute(Parent, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    SetAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    ShowWindow(Parent, SW_SHOWNA);
    ShowWindow(Window, SW_SHOWNA);
    UpdateWindow(Parent);
    UpdateWindow(Window);
    Settle();
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.BufferCount = 1;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Hr = Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Chain);
    ok(Hr == S_OK, "CreateSwapChainForHwnd returned %#lx\n", Hr);
    if (Chain)
    {
        Restore();
        Check("before the parent", "GGGGGGGG");
        Dc = GetDC(Window);
        FillRed(Dc, 0, 0, 200, 200);
        ReleaseDC(Window, Dc);
        Check("FillRect before the parent", "RRRRRRRR");
        SetWindowLongW(Window, GWL_STYLE, WS_CHILD | WS_VISIBLE);
        ok(SetParent(Window, Parent) != NULL, "SetParent failed, error %lu\n", GetLastError());
        SetWindowPos(Window, NULL, 20, 20, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        CheckMark("with a parent", FALSE);
        Present(Blue);
        Check("present with a parent", "BBBBBBBB");
        Present(Green);
        Check("second present with a parent", "GGGGGGGG");
        Chain->Release();
        Chain = NULL;
    }
    Context->ClearState();
    Context->Flush();
    DestroyWindow(Window);
    DestroyWindow(Parent);
    Settle();
}

static void CheckChildFrame(const char *Name, COLORREF Expected)
{
    POINT Point = {115, 25};
    HDC Screen = GetDC(NULL);
    COLORREF Color;

    Settle();
    ClientToScreen(Window, &Point);
    Color = GetPixel(Screen, Point.x, Point.y);
    ok(Color == Expected, "%s: the screen shows %06lx for the child, expected %06lx\n", Name, Color, Expected);
    ReleaseDC(NULL, Screen);
}

/* The window and its child both have a frame, and GDI draws over one of them */
static void TestBesideChildFrame(void)
{
    const BOOL NoTransition = TRUE;
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGISwapChain1 *Chains[2] = {};
    HWND Child, Other = NULL;
    HRESULT Hr;
    HDC Dc;

    trace("window with a child frame\n");
    Flip = FALSE;
    KeepBackground = TRUE;
    Top = Window = CreateWindowExW(WS_EX_TOPMOST, L"GdiOverFrame", L"", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                   100, 100, 300, 300, NULL, NULL, NULL, NULL);
    SetAttribute(Top, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    Child = CreateWindowExW(0, L"GdiOverFrame", L"", WS_CHILD | WS_VISIBLE, 100, 10, 30, 30, Top, NULL, NULL, NULL);
    ShowWindow(Top, SW_SHOW);
    UpdateWindow(Top);
    Settle();
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.BufferCount = 1;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Hr = Factory->CreateSwapChainForHwnd(Device, Top, &Desc, NULL, NULL, &Chains[0]);
    ok(Hr == S_OK, "CreateSwapChainForHwnd returned %#lx for the window\n", Hr);
    Hr = Factory->CreateSwapChainForHwnd(Device, Child, &Desc, NULL, NULL, &Chains[1]);
    ok(Hr == S_OK, "CreateSwapChainForHwnd returned %#lx for the child\n", Hr);
    if (Chains[0] && Chains[1])
    {
        Dc = GetDC(Top);
        Chain = Chains[1];
        Present(Blue);
        Chain = Chains[0];
        Restore();
        Check("two frames", "GGGGGGGG");
        CheckChildFrame("two frames", Blue);
        FillRed(Dc, 50, 50, 100, 100);
        Check("FillRect beside a child frame", "GRRRRGGG");
        CheckChildFrame("FillRect beside a child frame", Blue);
        Chain = Chains[1];
        Present(White);
        Chain = Chains[0];
        Check("present of the child after FillRect", "GRRRRGGG");
        CheckChildFrame("present of the child after FillRect", White);
        Restore();
        Check("present after FillRect beside a child frame", "GGGGGGGG");
        CheckChildFrame("present after FillRect beside a child frame", White);
        FillRed(Dc, 0, 0, 200, 200);
        Check("FillRect around a child frame", "RRRRRRRR");
        CheckChildFrame("FillRect around a child frame", White);
        ReleaseDC(Top, Dc);
        Restore();
        Dc = GetDC(Child);
        FillRed(Dc, 0, 0, 30, 30);
        Check("FillRect over the child frame", "GGGGGGGG");
        CheckChildFrame("FillRect over the child frame", Red);
        Restore();
        Check("present of the window after FillRect over the child", "GGGGGGGG");
        CheckChildFrame("present of the window after FillRect over the child", Red);
        Chain = Chains[1];
        Present(Blue);
        Chain = Chains[0];
        Check("present of the child after FillRect over it", "GGGGGGGG");
        CheckChildFrame("present of the child after FillRect over it", Blue);
        FillRed(Dc, 0, 0, 30, 30);
        ReleaseDC(Child, Dc);
        CheckChildFrame("second FillRect over the child frame", Red);
        Other = CreateWindowExW(WS_EX_TOPMOST, L"GdiOverFrame", L"", WS_POPUP | WS_CLIPCHILDREN,
                                420, 100, 200, 200, NULL, NULL, NULL, NULL);
        SetAttribute(Other, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
        ShowWindow(Other, SW_SHOWNA);
        ok(SetParent(Child, Other) == Top, "SetParent returned another window, error %lu\n", GetLastError());
        Chain = Chains[1];
        Present(White);
        Chain = Chains[0];
        Window = Other;
        CheckChildFrame("present of the child in another window", White);
        Window = Top;
    }
    for (UINT Index = 0; Index < ARRAYSIZE(Chains); ++Index)
    {
        if (Chains[Index])
            Chains[Index]->Release();
    }
    Chain = NULL;
    Context->ClearState();
    Context->Flush();
    if (Other)
        DestroyWindow(Other);
    DestroyWindow(Top);
    Settle();
}

START_TEST(gdi_over_frame)
{
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll"), Runtime = LoadLibraryW(L"d3d11.dll"), Image = LoadLibraryW(L"msimg32.dll");
    PFN_D3D11_CREATE_DEVICE Create = Runtime ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(Runtime, "D3D11CreateDevice")) : NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIDevice *Dxgi = NULL;
    WNDCLASSW Class = {};

    Flush = Dwm ? reinterpret_cast<PFN_FLUSH>(GetProcAddress(Dwm, "DwmFlush")) : NULL;
    SetAttribute = Dwm ? reinterpret_cast<PFN_SET_ATTRIBUTE>(GetProcAddress(Dwm, "DwmSetWindowAttribute")) : NULL;
    Blend = Image ? reinterpret_cast<PFN_ALPHA_BLEND>(GetProcAddress(Image, "AlphaBlend")) : NULL;
    if (Create && FAILED(Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                                D3D11_SDK_VERSION, &Device, NULL, &Context)))
        Create(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (Device && SUCCEEDED(Device->QueryInterface(IID_PPV_ARGS(&Dxgi))) && SUCCEEDED(Dxgi->GetAdapter(&Adapter)))
        Adapter->GetParent(IID_PPV_ARGS(&Factory));
    ok(Flush && SetAttribute && Blend && Factory, "The test needs DWM, AlphaBlend and a Direct3D 11 device\n");
    CreateComposition = reinterpret_cast<PFN_CREATE_COMPOSITION>(GetProcAddress(LoadLibraryW(L"dcomp.dll"), "DCompositionCreateDevice"));
    ok(CreateComposition != NULL, "The test needs DirectComposition\n");
    IsLiberNT = is_reactos();
    if (Flush && SetAttribute && Blend && Factory)
    {
        Class.style = CS_OWNDC;
        Class.lpfnWndProc = WindowProc;
        Class.lpszClassName = L"GdiOverFrame";
        Class.hbrBackground = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
        RegisterClassW(&Class);
        TestKind("window", 0, WS_OVERLAPPEDWINDOW, FALSE, DXGI_SWAP_EFFECT_DISCARD);
        TestKind("child window", 0, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, TRUE, DXGI_SWAP_EFFECT_DISCARD);
        TestKind("layered window", WS_EX_LAYERED, WS_POPUP, FALSE, DXGI_SWAP_EFFECT_DISCARD);
        TestKind("flip window", 0, WS_OVERLAPPEDWINDOW, FALSE, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL);
        TestParentAfterDrawing();
        TestBesideChildFrame();
        UnregisterClassW(L"GdiOverFrame", NULL);
    }
    if (Adapter)
        Adapter->Release();
    if (Dxgi)
        Dxgi->Release();
    if (Factory)
        Factory->Release();
    if (Context)
        Context->Release();
    if (Device)
        Device->Release();
}
