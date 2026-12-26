/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which presented frames a read of the window's own pixels returns
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwmapi.h>

typedef HRESULT (WINAPI *PFN_FLUSH)(void);
typedef HRESULT (WINAPI *PFN_SET_ATTRIBUTE)(HWND, DWORD, const void *, DWORD);

static PFN_FLUSH Flush;
static PFN_SET_ATTRIBUTE SetAttribute;
static PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN CreateDevice;

static void CheckReads(const char *Name, HWND Window, BOOL Readable)
{
    const COLORREF Green = RGB(0, 255, 0), White = RGB(255, 255, 255);
    const COLORREF Expected = Readable ? Green : White;
    RECT Client, Frame;
    POINT Origin = {0, 0};
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 1, 1);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    COLORREF Color;

    GetClientRect(Window, &Client);
    GetWindowRect(Window, &Frame);
    ClientToScreen(Window, &Origin);
    Color = GetPixel(Screen, Origin.x + Client.right / 2, Origin.y + Client.bottom / 2);
    ok(Color == Green, "%s: the screen shows %06lx\n", Name, Color);
    for (int Whole = 0; Whole < 2; ++Whole)
    {
        HDC Dc = Whole ? GetWindowDC(Window) : GetDC(Window);
        int X = Client.right / 2 + (Whole ? Origin.x - Frame.left : 0);
        int Y = Client.bottom / 2 + (Whole ? Origin.y - Frame.top : 0);

        Color = GetPixel(Dc, X, Y);
        ok(Color == Expected, "%s: GetPixel on the %s DC gives %06lx, expected %06lx\n", Name,
           Whole ? "window" : "client", Color, Expected);
        ok(BitBlt(Memory, 0, 0, 1, 1, Dc, X, Y, SRCCOPY), "%s: BitBlt failed: %lu\n", Name, GetLastError());
        Color = GetPixel(Memory, 0, 0);
        ok(Color == Expected, "%s: BitBlt from the %s DC gives %06lx, expected %06lx\n", Name,
           Whole ? "window" : "client", Color, Expected);
        ReleaseDC(Window, Dc);
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

static void CheckPixel(const char *Name, const char *Place, HDC Dc, HDC Memory, int X, int Y, COLORREF Expected)
{
    COLORREF Color = GetPixel(Dc, X, Y);

    ok(Color == Expected, "%s: GetPixel %s gives %06lx, expected %06lx\n", Name, Place, Color, Expected);
    if (Expected == CLR_INVALID)
        return;
    ok(BitBlt(Memory, 0, 0, 1, 1, Dc, X, Y, SRCCOPY), "%s: BitBlt %s failed: %lu\n", Name, Place, GetLastError());
    Color = GetPixel(Memory, 0, 0);
    ok(Color == Expected, "%s: BitBlt %s gives %06lx, expected %06lx\n", Name, Place, Color, Expected);
}

/* The last pixel on each side of the client area and the first one outside of it */
static void CheckBorders(const char *Name, HWND Window, COLORREF Inside)
{
    static const struct
    {
        const char *Name;
        POINT WindowOrigin;
        POINT ViewportOrigin;
    }
    Origins[] =
    {
        {"at the origin", {0, 0}, {0, 0}},
        {"with a window origin", {23, 11}, {0, 0}},
        {"with a viewport origin", {0, 0}, {7, 31}},
        {"with both origins", {-9, 14}, {19, -6}},
    };
    RECT Client, Frame;
    POINT Origin = {0, 0};
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 1, 1);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);

    GetClientRect(Window, &Client);
    GetWindowRect(Window, &Frame);
    ClientToScreen(Window, &Origin);
    for (int Whole = 0; Whole < 2; ++Whole)
    {
        HDC Dc = Whole ? GetWindowDC(Window) : GetDC(Window);

        for (UINT Index = 0; Index < ARRAYSIZE(Origins); ++Index)
        {
            const POINT From = Origins[Index].WindowOrigin, To = Origins[Index].ViewportOrigin;
            const int Left = (Whole ? Origin.x - Frame.left : 0) + From.x - To.x;
            const int Top = (Whole ? Origin.y - Frame.top : 0) + From.y - To.y;
            const int Right = Left + Client.right, Bottom = Top + Client.bottom;
            const int MiddleX = (Left + Right) / 2, MiddleY = (Top + Bottom) / 2;
            const struct
            {
                const char *Name;
                int X, Y;
                BOOL Inside;
            }
            Points[] =
            {
                {"first pixel", Left, Top, TRUE},
                {"last pixel of the first row", Right - 1, Top, TRUE},
                {"first pixel of the last row", Left, Bottom - 1, TRUE},
                {"last pixel", Right - 1, Bottom - 1, TRUE},
                {"left of the client area", Left - 1, MiddleY, FALSE},
                {"above the client area", MiddleX, Top - 1, FALSE},
                {"right of the client area", Right, MiddleY, FALSE},
                {"below the client area", MiddleX, Bottom, FALSE},
            };

            SetWindowOrgEx(Dc, From.x, From.y, NULL);
            SetViewportOrgEx(Dc, To.x, To.y, NULL);
            for (UINT Point = 0; Point < ARRAYSIZE(Points); ++Point)
            {
                char Place[128];

                sprintf(Place, "on the %s DC %s, %s,", Whole ? "window" : "client", Origins[Index].Name,
                        Points[Point].Name);
                if (Points[Point].Inside)
                    CheckPixel(Name, Place, Dc, Memory, Points[Point].X, Points[Point].Y, Inside);
                else if (!Whole)
                    CheckPixel(Name, Place, Dc, Memory, Points[Point].X, Points[Point].Y, CLR_INVALID);
                else if ((GetWindowLongW(Window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION)
                {
                    COLORREF Color = GetPixel(Dc, Points[Point].X, Points[Point].Y);

                    ok(Color != Inside && Color != CLR_INVALID, "%s: GetPixel %s gives %06lx\n", Name, Place, Color);
                }
                else
                    CheckPixel(Name, Place, Dc, Memory, Points[Point].X, Points[Point].Y, CLR_INVALID);
            }
        }
        SetWindowOrgEx(Dc, 0, 0, NULL);
        SetViewportOrgEx(Dc, 0, 0, NULL);
        ReleaseDC(Window, Dc);
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

static void PresentColor(const char *Name, IDXGISwapChain *Chain, ID3D11Device *Device, ID3D11DeviceContext *Context,
                         COLORREF Value)
{
    const FLOAT Color[4] = {GetRValue(Value) / 255.0f, GetGValue(Value) / 255.0f, GetBValue(Value) / 255.0f, 1.0f};
    ID3D11Texture2D *Buffer = NULL;
    ID3D11RenderTargetView *View = NULL;
    HRESULT Result;

    ok(Chain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&Buffer) == S_OK, "%s: GetBuffer failed\n", Name);
    ok(Device->CreateRenderTargetView(Buffer, NULL, &View) == S_OK, "%s: no view\n", Name);
    Context->ClearRenderTargetView(View, Color);
    View->Release();
    Buffer->Release();
    Result = Chain->Present(1, 0);
    ok(Result == S_OK, "%s: Present gives %08lx\n", Name, Result);
    ok(Flush() == S_OK, "%s: DwmFlush failed\n", Name);
}

static void PresentFrame(const char *Name, IDXGISwapChain *Chain, ID3D11Device *Device, ID3D11DeviceContext *Context)
{
    PresentColor(Name, Chain, Device, Context, RGB(0, 255, 0));
}

static void CheckRepeated(const char *Name, const char *After, HWND Window, COLORREF Expected)
{
    HDC Dc = GetDC(Window);

    for (int Index = 0; Index < 20; ++Index)
    {
        COLORREF Color = GetPixel(Dc, 150 + Index, 100);

        ok(Color == Expected, "%s: read %d after %s gives %06lx, expected %06lx\n", Name, Index, After, Color, Expected);
    }
    ReleaseDC(Window, Dc);
}

/* Reads that follow each other give the same pixels, and the first one after a change gives the new ones */
static void CheckChanges(const char *Name, HWND Window, BOOL Readable, IDXGISwapChain *Chain, ID3D11Device *Device,
                         ID3D11DeviceContext *Context)
{
    static const COLORREF Colors[] = {RGB(255, 0, 0), RGB(0, 0, 255), RGB(255, 0, 255), RGB(0, 255, 0)};
    const COLORREF White = RGB(255, 255, 255);
    RECT Frame;

    for (UINT Index = 0; Index < ARRAYSIZE(Colors); ++Index)
    {
        PresentColor(Name, Chain, Device, Context, Colors[Index]);
        CheckRepeated(Name, "a present", Window, Readable ? Colors[Index] : White);
    }
    GetWindowRect(Window, &Frame);
    SetWindowPos(Window, NULL, Frame.left + 40, Frame.top + 30, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    CheckRepeated(Name, "a move", Window, Readable ? RGB(0, 255, 0) : White);
    SetWindowPos(Window, NULL, Frame.left, Frame.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    PresentColor(Name, Chain, Device, Context, Colors[0]);
    CheckRepeated(Name, "a move and a present", Window, Readable ? Colors[0] : White);
    ok(SetWindowDisplayAffinity(Window, WDA_MONITOR), "%s: protection failed: %lu\n", Name, GetLastError());
    PresentColor(Name, Chain, Device, Context, Colors[1]);
    ok(SetWindowDisplayAffinity(Window, WDA_NONE), "%s: no protection failed: %lu\n", Name, GetLastError());
    PresentColor(Name, Chain, Device, Context, Colors[2]);
    CheckRepeated(Name, "the end of the protection", Window, Readable ? Colors[2] : White);
    PresentFrame(Name, Chain, Device, Context);
}

/* A new child covers the frame. GetPixel leaves the area of a child only with CS_PARENTDC, BitBlt always */
static void CheckChildren(const char *Name, HWND Window, COLORREF Parent, IDXGISwapChain *Chain, ID3D11Device *Device,
                          ID3D11DeviceContext *Context)
{
    const COLORREF White = RGB(255, 255, 255);
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 1, 1);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);

    for (int ParentDc = 0; ParentDc < 2; ++ParentDc)
    {
        HWND Child = CreateWindowExW(0, ParentDc ? L"WindowReadParentDc" : L"WindowReadChild", NULL,
                                     WS_CHILD | WS_VISIBLE, 40, 50, 60, 70, Window, NULL, GetModuleHandleW(NULL), NULL);
        const char *Kind = ParentDc ? "of a CS_PARENTDC child" : "of a child";
        const POINT Points[] = {{0, 0}, {59, 0}, {0, 69}, {59, 69}, {-1, 0}, {0, -1}, {60, 0}, {0, 70}, {-40, -50},
                                {-41, -50}};
        HDC Dc;

        ok(Child != NULL, "%s: no child window\n", Name);
        ok(Flush() == S_OK, "%s: DwmFlush failed\n", Name);
        if (GetWindowLongW(Window, GWL_STYLE) & WS_CLIPCHILDREN)
            PresentFrame(Name, Chain, Device, Context);
        Dc = GetDC(Child);
        for (UINT Index = 0; Index < ARRAYSIZE(Points); ++Index)
        {
            const COLORREF Expected = Index < 4 ? White : Parent;
            const int X = Points[Index].x, Y = Points[Index].y;
            const BOOL Reachable = Index < 4 || (ParentDc && Index < 9);
            COLORREF Color = GetPixel(Dc, X, Y);

            ok(Color == (Reachable ? Expected : CLR_INVALID), "%s: GetPixel %s at %d, %d gives %06lx\n", Name, Kind, X,
               Y, Color);
            if (Index == 9)
                continue;
            ok(BitBlt(Memory, 0, 0, 1, 1, Dc, X, Y, SRCCOPY), "%s: BitBlt %s failed: %lu\n", Name, Kind,
               GetLastError());
            Color = GetPixel(Memory, 0, 0);
            ok(Color == Expected, "%s: BitBlt %s at %d, %d gives %06lx, expected %06lx\n", Name, Kind, X, Y, Color,
               Expected);
        }
        ReleaseDC(Child, Dc);
        DestroyWindow(Child);
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

/* The left half of the frame is red and the right half blue. The DC counts from the right */
static void CheckMirrored(const char *Name, HWND Window, IDXGISwapChain *Chain, ID3D11Device *Device,
                          ID3D11DeviceContext *Context)
{
    static UINT Pixels[400 * 300];
    const COLORREF Red = RGB(255, 0, 0), Blue = RGB(0, 0, 255);
    RECT Client, Frame, Area;
    HDC Screen = GetDC(NULL);
    ID3D11Texture2D *Buffer = NULL;

    GetClientRect(Window, &Client);
    GetWindowRect(Window, &Frame);
    Area = Client;
    MapWindowPoints(Window, NULL, (POINT *)&Area, 2);
    ok(Area.left < Area.right, "%s: the client area is %ld to %ld\n", Name, Area.left, Area.right);
    for (LONG Index = 0; Index < Client.right * Client.bottom; ++Index)
        Pixels[Index] = Index % Client.right < Client.right / 2 ? 0xffff0000 : 0xff0000ff;
    for (int Index = 0; Index < 3; ++Index)
    {
        ok(Chain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&Buffer) == S_OK, "%s: GetBuffer failed\n", Name);
        Context->UpdateSubresource(Buffer, 0, NULL, Pixels, Client.right * sizeof(UINT), 0);
        Buffer->Release();
        ok(Chain->Present(1, 0) == S_OK, "%s: Present failed\n", Name);
        ok(Flush() == S_OK, "%s: DwmFlush failed\n", Name);
    }
    ok(GetPixel(Screen, Area.left + 5, Area.top + 5) == Red, "%s: the left side is not red\n", Name);
    ok(GetPixel(Screen, Area.right - 6, Area.top + 5) == Blue, "%s: the right side is not blue\n", Name);
    for (int Whole = 0; Whole < 2; ++Whole)
    {
        const RECT *Bounds = Whole ? &Frame : &Area;
        const int Width = Bounds->right - Bounds->left, Height = Bounds->bottom - Bounds->top;
        const int Middle = (Area.left + Area.right) / 2;
        const POINT Points[] = {{Area.left, Area.top}, {Area.right - 1, Area.top}, {Area.left, Area.bottom - 1},
                                {Area.right - 1, Area.bottom - 1}, {Middle - 20, Area.top + 40},
                                {Middle + 20, Area.top + 40}};
        HDC Dc = Whole ? GetWindowDC(Window) : GetDC(Window);
        HDC Memory = CreateCompatibleDC(Screen), Mirrored = CreateCompatibleDC(Screen);
        HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 1, 1), Large = CreateCompatibleBitmap(Screen, Width, Height);
        HGDIOBJ Old = SelectObject(Memory, Bitmap), OldLarge = SelectObject(Mirrored, Large);

        ok(GetLayout(Dc) == LAYOUT_RTL, "%s: the layout is %lx\n", Name, GetLayout(Dc));
        SetLayout(Mirrored, LAYOUT_RTL);
        ok(BitBlt(Mirrored, 0, 0, Width, Height, Dc, 0, 0, SRCCOPY), "%s: BitBlt failed\n", Name);
        for (UINT Index = 0; Index < ARRAYSIZE(Points); ++Index)
        {
            const int X = Bounds->right - 1 - Points[Index].x, Y = Points[Index].y - Bounds->top;
            const COLORREF Expected = GetPixel(Screen, Points[Index].x, Points[Index].y);
            COLORREF Color = GetPixel(Dc, X, Y);

            ok(Color == Expected, "%s: GetPixel %d, %u gives %06lx, expected %06lx\n", Name, Whole, Index, Color,
               Expected);
            ok(BitBlt(Memory, 0, 0, 1, 1, Dc, X, Y, SRCCOPY), "%s: BitBlt failed\n", Name);
            Color = GetPixel(Memory, 0, 0);
            ok(Color == Expected, "%s: BitBlt %d, %u gives %06lx, expected %06lx\n", Name, Whole, Index, Color,
               Expected);
            Color = GetPixel(Mirrored, X, Y);
            ok(Color == Expected, "%s: the copy %d, %u gives %06lx, expected %06lx\n", Name, Whole, Index, Color,
               Expected);
        }
        SelectObject(Memory, Old);
        SelectObject(Mirrored, OldLarge);
        DeleteObject(Bitmap);
        DeleteObject(Large);
        DeleteDC(Memory);
        DeleteDC(Mirrored);
        ReleaseDC(Window, Dc);
    }
    ReleaseDC(NULL, Screen);
}

/* A cloaked window is not on the screen, but its frames can still be read */
static void CheckCloaked(const char *Name, HWND Window, IDXGISwapChain *Chain, ID3D11Device *Device,
                         ID3D11DeviceContext *Context)
{
    const COLORREF Magenta = RGB(255, 0, 255);
    BOOL Cloak = TRUE;

    ok(SetAttribute(Window, DWMWA_CLOAK, &Cloak, sizeof(Cloak)) == S_OK, "%s: no cloak\n", Name);
    PresentColor(Name, Chain, Device, Context, Magenta);
    CheckRepeated(Name, "a present to a cloaked window", Window, Magenta);
    Cloak = FALSE;
    ok(SetAttribute(Window, DWMWA_CLOAK, &Cloak, sizeof(Cloak)) == S_OK, "%s: still cloaked\n", Name);
    PresentFrame(Name, Chain, Device, Context);
}

static void TestPresent(const char *Name, DWORD Style, DXGI_SWAP_EFFECT Effect, BOOL Readable, DWORD ExStyle = 0)
{
    DXGI_SWAP_CHAIN_DESC Desc = {};
    IDXGISwapChain *Chain = NULL;
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    HRESULT Result;
    BOOL NoTransitions = TRUE;
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | ExStyle, L"WindowRead", L"Window read", Style, 100, 100, 400, 300,
                                  NULL, NULL, GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "%s: CreateWindowExW failed: %lu\n", Name, GetLastError());
    if (Window == NULL)
        return;
    Result = SetAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransitions, sizeof(NoTransitions));
    ok(Result == S_OK, "%s: DwmSetWindowAttribute gives %08lx\n", Name, Result);
    ShowWindow(Window, SW_SHOW);
    UpdateWindow(Window);
    Desc.BufferCount = 2;
    Desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.OutputWindow = Window;
    Desc.SampleDesc.Count = 1;
    Desc.Windowed = TRUE;
    Desc.SwapEffect = Effect;
    Result = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Desc, &Chain, &Device,
                          NULL, &Context);
    if (FAILED(Result))
        Result = CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Desc, &Chain, &Device,
                              NULL, &Context);
    ok(Result == S_OK, "%s: D3D11CreateDeviceAndSwapChain gives %08lx\n", Name, Result);
    if (SUCCEEDED(Result))
    {
        for (int Frame = 0; Frame < 4; ++Frame)
            PresentFrame(Name, Chain, Device, Context);
        if (ExStyle & WS_EX_LAYOUTRTL)
        {
            CheckMirrored(Name, Window, Chain, Device, Context);
        }
        else
        {
            CheckReads(Name, Window, Readable);
            CheckBorders(Name, Window, Readable ? RGB(0, 255, 0) : RGB(255, 255, 255));
            CheckChanges(Name, Window, Readable, Chain, Device, Context);
            CheckChildren(Name, Window, Readable ? RGB(0, 255, 0) : RGB(255, 255, 255), Chain, Device, Context);
            if (Readable)
                CheckCloaked(Name, Window, Chain, Device, Context);
        }
        Chain->Release();
        Context->Release();
        Device->Release();
    }
    DestroyWindow(Window);
}

START_TEST(window_read)
{
    WNDCLASSW Class = {};

    Flush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    SetAttribute = (PFN_SET_ATTRIBUTE)GetProcAddress(GetModuleHandleW(L"dwmapi.dll"), "DwmSetWindowAttribute");
    if (Flush == NULL || SetAttribute == NULL || Flush() != S_OK)
    {
        skip("The desktop is not composed\n");
        return;
    }
    CreateDevice = (PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN)GetProcAddress(LoadLibraryW(L"d3d11.dll"),
                                                                          "D3D11CreateDeviceAndSwapChain");
    ok(CreateDevice != NULL, "D3D11CreateDeviceAndSwapChain is missing\n");
    if (CreateDevice == NULL)
        return;
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"WindowRead";
    RegisterClassW(&Class);
    Class.lpszClassName = L"WindowReadChild";
    RegisterClassW(&Class);
    Class.style = CS_PARENTDC;
    Class.lpszClassName = L"WindowReadParentDc";
    RegisterClassW(&Class);
    TestPresent("blt, caption", WS_OVERLAPPEDWINDOW, DXGI_SWAP_EFFECT_DISCARD, TRUE);
    TestPresent("blt, popup", WS_POPUP, DXGI_SWAP_EFFECT_DISCARD, TRUE);
    TestPresent("blt, caption, clipped children", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, DXGI_SWAP_EFFECT_DISCARD,
                TRUE);
    TestPresent("blt, popup, clipped children", WS_POPUP | WS_CLIPCHILDREN, DXGI_SWAP_EFFECT_DISCARD, TRUE);
    TestPresent("blt, right to left", WS_OVERLAPPEDWINDOW, DXGI_SWAP_EFFECT_DISCARD, TRUE, WS_EX_LAYOUTRTL);
    TestPresent("flip, caption", WS_OVERLAPPEDWINDOW, DXGI_SWAP_EFFECT_FLIP_DISCARD, FALSE);
    TestPresent("flip, popup", WS_POPUP, DXGI_SWAP_EFFECT_FLIP_DISCARD, FALSE);
    UnregisterClassW(L"WindowRead", Class.hInstance);
    UnregisterClassW(L"WindowReadChild", Class.hInstance);
    UnregisterClassW(L"WindowReadParentDc", Class.hInstance);
}
