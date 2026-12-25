/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test windows that DwmSetWindowAttribute cloaks
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <stdio.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwmapi.h>

#define SIZE 100
#define CLOAKED_PRESENTS 40

static HRESULT (WINAPI *SetAttribute)(HWND, DWORD, LPCVOID, DWORD);
static HRESULT (WINAPI *GetAttribute)(HWND, DWORD, PVOID, DWORD);
static HRESULT (WINAPI *Flush)(void);

static const COLORREF Yellow = RGB(255, 255, 0), Red = RGB(255, 0, 0), Green = RGB(0, 255, 0), Blue = RGB(0, 0, 255);

static void DispatchAll(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static HWND CreateColored(COLORREF Color, DWORD ExStyle, DWORD Style, int x, int y, int Width, int Height, HWND Parent)
{
    const BOOL Disabled = TRUE;
    WNDCLASSW Class = {};
    WCHAR Name[40];
    HWND Window;

    wsprintfW(Name, L"window_cloak_%06lx", Color);
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = Name;
    if (!GetClassInfoW(Class.hInstance, Name, &Class))
    {
        Class.hbrBackground = CreateSolidBrush(Color);
        RegisterClassW(&Class);
    }
    Window = CreateWindowExW(ExStyle, Name, Name, Style, x, y, Width, Height, Parent, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowEx failed, error %lu\n", GetLastError());
    if (Style & WS_CHILD)
        return Window;
    if (ExStyle & WS_EX_LAYERED)
        SetLayeredWindowAttributes(Window, 0, 255, LWA_ALPHA);
    SetAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &Disabled, sizeof(Disabled));
    return Window;
}

static HWND CreatePopup(COLORREF Color, int x, int y, HWND Owner)
{
    HWND Window = CreateColored(Color, WS_EX_TOPMOST | WS_EX_NOACTIVATE, WS_POPUP, x, y, SIZE, SIZE, Owner);

    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    return Window;
}

static HRESULT Cloak(HWND Window, BOOL Cloaked)
{
    return SetAttribute(Window, DWMWA_CLOAK, &Cloaked, sizeof(Cloaked));
}

static COLORREF ScreenPixel(int x, int y)
{
    COLORREF Color;
    HDC Screen;

    DispatchAll();
    Flush();
    Flush();
    Screen = GetDC(NULL);
    Color = GetPixel(Screen, x, y);
    ReleaseDC(NULL, Screen);
    return Color;
}

#define ok_window(Step, Window, x, y, Cloaked, Color, Hit) ok_window_(__LINE__, Step, Window, x, y, Cloaked, Color, Hit)
static void ok_window_(int Line, const char *Step, HWND Window, int x, int y, DWORD Cloaked, COLORREF Color, BOOL Hit)
{
    const COLORREF Pixel = ScreenPixel(x, y);
    const POINT Point = { x, y };
    DWORD Value = 0xdeadbeef;
    HRESULT Hr = GetAttribute(Window, DWMWA_CLOAKED, &Value, sizeof(Value));

    ok_(__FILE__, Line)(Hr == S_OK && Value == Cloaked, "%s: cloaked %#lx (%#lx), expected %#lx\n",
                             Step, Value, Hr, Cloaked);
    ok_(__FILE__, Line)(Pixel == Color, "%s: the screen shows %06lx, expected %06lx\n", Step, Pixel, Color);
    ok_(__FILE__, Line)((WindowFromPoint(Point) == Window) == Hit, "%s: the window is%s at the point\n",
                             Step, Hit ? " not" : "");
}

static void ok_own_pixel(const char *Step, HWND Window, COLORREF Color)
{
    HDC Dc = GetDC(Window);
    const COLORREF Pixel = GetPixel(Dc, 20, 20);

    ReleaseDC(Window, Dc);
    ok(Pixel == Color, "%s: the window DC holds %06lx, expected %06lx\n", Step, Pixel, Color);
}

static BOOL CALLBACK CountProperty(HWND Window, LPWSTR Name, HANDLE Data, ULONG_PTR Count)
{
    ++*reinterpret_cast<UINT *>(Count);
    return TRUE;
}

static UINT CountProperties(HWND Window)
{
    UINT Count = 0;

    EnumPropsExW(Window, CountProperty, reinterpret_cast<LPARAM>(&Count));
    return Count;
}

/* Programs neither find nor remove what the system keeps with a window */
static void ok_no_atoms(const char *Step, HWND Window)
{
    UINT Found = 0, Removed = 0;

    for (UINT Atom = MAXINTATOM; Atom <= 0xffff; ++Atom)
    {
        if (GetPropW(Window, MAKEINTRESOURCEW(Atom)))
            ++Found;
        if (RemovePropW(Window, MAKEINTRESOURCEW(Atom)))
            ++Removed;
    }
    ok(Found == 0, "%s: GetProp finds %u properties\n", Step, Found);
    ok(Removed == 0, "%s: RemoveProp removes %u properties\n", Step, Removed);
}

static void TestKind(const char *Name, DWORD ExStyle, DWORD Style, BOOL Bitmap)
{
    HWND Window = CreateColored(Red, WS_EX_TOPMOST | ExStyle, Style, 100, 100, 300, 200, NULL);
    const RECT Client = { 0, 0, 300, 200 };
    DWORD Value = 0;
    UINT Listed, Properties;
    HBRUSH Brush;
    HRESULT Hr;
    HDC Dc;

    trace("%s\n", Name);
    ShowWindow(Window, SW_SHOW);
    UpdateWindow(Window);
    ok_window("shown", Window, 250, 200, 0, Bitmap ? Red : Yellow, TRUE);
    Properties = CountProperties(Window);

    Hr = Cloak(Window, TRUE);
    ok(Hr == S_OK, "DWMWA_CLOAK returned %#lx\n", Hr);
    ok_window("cloaked", Window, 250, 200, DWM_CLOAKED_APP, Yellow, FALSE);
    ok(IsWindowVisible(Window), "The cloaked window is not visible\n");
    if (Bitmap)
        ok_own_pixel("cloaked", Window, Red);
    Listed = CountProperties(Window);
    ok(Listed == Properties, "EnumPropsEx lists %u properties of the cloaked window, %u before\n", Listed, Properties);
    ok_no_atoms("cloaked", Window);
    ok_window("cloaked, properties looked up", Window, 250, 200, DWM_CLOAKED_APP, Yellow, FALSE);
    Hr = GetAttribute(Window, DWMWA_CLOAK, &Value, sizeof(Value));
    ok(Hr == E_INVALIDARG, "Reading DWMWA_CLOAK returned %#lx\n", Hr);

    MoveWindow(Window, 140, 140, 300, 200, TRUE);
    ok_window("cloaked and moved", Window, 250, 200, DWM_CLOAKED_APP, Yellow, FALSE);
    ShowWindow(Window, SW_HIDE);
    ok_window("cloaked and hidden", Window, 250, 200, DWM_CLOAKED_APP, Yellow, FALSE);
    ShowWindow(Window, SW_SHOWNA);
    ok_window("cloaked and shown again", Window, 250, 200, DWM_CLOAKED_APP, Yellow, FALSE);

    Dc = GetDC(Window);
    Brush = CreateSolidBrush(Green);
    FillRect(Dc, &Client, Brush);
    DeleteObject(Brush);
    ReleaseDC(Window, Dc);
    ok_window("cloaked and painted", Window, 250, 200, DWM_CLOAKED_APP, Yellow, FALSE);
    if (Bitmap)
        ok_own_pixel("cloaked and painted", Window, Green);

    Hr = Cloak(Window, TRUE);
    ok(Hr == S_OK, "A second DWMWA_CLOAK returned %#lx\n", Hr);
    Hr = Cloak(Window, FALSE);
    ok(Hr == S_OK, "Clearing DWMWA_CLOAK returned %#lx\n", Hr);
    ok_window("uncloaked", Window, 250, 200, 0, Bitmap ? Green : Yellow, TRUE);
    Hr = Cloak(Window, FALSE);
    ok(Hr == S_OK, "Clearing DWMWA_CLOAK twice returned %#lx\n", Hr);
    DestroyWindow(Window);
}

static void ok_owners(const char *Step, const HWND *Windows, const COLORREF *Colors, UINT Cloaked)
{
    for (UINT Index = 0; Index < 3; ++Index)
    {
        const BOOL Hidden = !!(Cloaked & (1 << Index));
        char Name[80];

        sprintf(Name, "%s, window %u", Step, Index);
        ok_window(Name, Windows[Index], 150 + 150 * (int)Index, 150, Hidden ? DWM_CLOAKED_APP : 0,
                  Hidden ? Yellow : Colors[Index], !Hidden);
    }
}

/* Cloaking a window cloaks the windows it owns, and uncloaking it uncloaks them */
static void TestOwners(void)
{
    const COLORREF Colors[] = { Red, Green, Blue };
    HWND Windows[3], Late;
    HRESULT Hr;

    Windows[0] = CreatePopup(Red, 100, 100, NULL);
    Windows[1] = CreatePopup(Green, 250, 100, Windows[0]);
    Windows[2] = CreatePopup(Blue, 400, 100, Windows[1]);
    ok_owners("shown", Windows, Colors, 0);
    Cloak(Windows[0], TRUE);
    ok_owners("owner cloaked", Windows, Colors, 7);
    Hr = Cloak(Windows[1], FALSE);
    ok(Hr == E_INVALIDARG, "Uncloaking an owned window returned %#lx\n", Hr);
    ok_owners("owned uncloaked", Windows, Colors, 7);
    Late = CreatePopup(Red, 250, 250, Windows[0]);
    ok_window("owned, made later", Late, 300, 300, DWM_CLOAKED_APP, Yellow, FALSE);
    Cloak(Windows[0], FALSE);
    ok_owners("owner uncloaked", Windows, Colors, 0);
    ok_window("owned, made later, uncloaked", Late, 300, 300, 0, Red, TRUE);
    DestroyWindow(Late);
    Cloak(Windows[1], TRUE);
    ok_owners("owned cloaked", Windows, Colors, 6);
    Cloak(Windows[0], TRUE);
    Cloak(Windows[0], FALSE);
    ok_owners("owner cloaked and uncloaked", Windows, Colors, 0);

    Cloak(Windows[0], TRUE);
    SetWindowLongPtrW(Windows[1], GWLP_HWNDPARENT, 0);
    ok_owners("owner taken away", Windows, Colors, 7);
    Cloak(Windows[1], FALSE);
    ok_owners("not owned, uncloaked", Windows, Colors, 1);
    SetWindowLongPtrW(Windows[1], GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(Windows[0]));
    ok_owners("cloaked owner", Windows, Colors, 7);
    Cloak(Windows[0], FALSE);
    ok_owners("cloaked owner uncloaked", Windows, Colors, 0);
    DestroyWindow(Windows[0]);
}

static void TestChild(void)
{
    HWND Parent = CreateColored(Red, WS_EX_TOPMOST, WS_POPUP, 100, 100, 300, 200, NULL);
    HWND Child = CreateColored(Green, 0, WS_CHILD | WS_VISIBLE, 100, 50, SIZE, SIZE, Parent);
    UINT Listed;
    HRESULT Hr;

    Hr = Cloak(Parent, TRUE);
    ok(Hr == S_OK, "Cloaking a hidden window returned %#lx\n", Hr);
    Listed = CountProperties(Parent);
    ok(Listed == 0, "EnumPropsEx lists %u properties of a window that was never shown\n", Listed);
    ShowWindow(Parent, SW_SHOWNOACTIVATE);
    UpdateWindow(Parent);
    ok_window("parent cloaked before it is shown", Parent, 120, 110, DWM_CLOAKED_APP, Yellow, FALSE);
    ok_window("child of a cloaked window", Child, 250, 200, DWM_CLOAKED_APP | DWM_CLOAKED_INHERITED, Yellow, FALSE);
    Cloak(Parent, FALSE);
    ok_window("child of an uncloaked window", Child, 250, 200, 0, Green, TRUE);
    Hr = Cloak(Child, TRUE);
    ok(Hr == E_HANDLE, "Cloaking a child window returned %#lx\n", Hr);
    ok_window("child", Child, 250, 200, 0, Green, TRUE);
    DestroyWindow(Parent);
}

static void TestArguments(char **Argv)
{
    static const struct { DWORD Size; HRESULT Result; } Sizes[] =
    {
        { 0, E_INVALIDARG }, { 1, E_INVALIDARG }, { 3, E_INVALIDARG }, { 5, S_OK }, { 8, S_OK }
    };
    HWND Window = CreatePopup(Red, 100, 100, NULL);
    PROCESS_INFORMATION Process;
    STARTUPINFOA Startup = { sizeof(Startup) };
    ULONGLONG Value = 7;
    char Command[MAX_PATH + 60];
    DWORD Exit = 0;
    HRESULT Hr;

    Hr = Cloak(NULL, TRUE);
    ok(Hr == E_HANDLE, "No window: %#lx\n", Hr);
    Hr = Cloak(GetDesktopWindow(), TRUE);
    ok(Hr == E_HANDLE, "Desktop window: %#lx\n", Hr);
    for (UINT Index = 0; Index < ARRAYSIZE(Sizes); ++Index)
    {
        Hr = SetAttribute(Window, DWMWA_CLOAK, &Value, Sizes[Index].Size);
        ok(Hr == Sizes[Index].Result, "Size %lu: %#lx\n", Sizes[Index].Size, Hr);
        ok_window("sizes", Window, 150, 150, Hr == S_OK ? DWM_CLOAKED_APP : 0, Hr == S_OK ? Yellow : Red, Hr != S_OK);
        Cloak(Window, FALSE);
    }
    Hr = SetAttribute(Window, DWMWA_CLOAKED, &Value, sizeof(DWORD));
    ok(Hr == E_INVALIDARG, "Setting DWMWA_CLOAKED returned %#lx\n", Hr);

    sprintf(Command, "\"%s\" window_cloak %Ix", Argv[0], reinterpret_cast<size_t>(Window));
    if (CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &Exit);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    ok(Exit == (DWORD)E_ACCESSDENIED, "Another process got %#lx\n", Exit);
    ok_window("other process", Window, 150, 150, 0, Red, TRUE);
    DestroyWindow(Window);
}

static HRESULT Draw(ID3D11Device *Device, ID3D11DeviceContext *Context, IDXGISwapChain1 *Chain,
                    COLORREF Color, UINT Interval)
{
    const float Values[4] = { GetRValue(Color) / 255.0f, GetGValue(Color) / 255.0f, GetBValue(Color) / 255.0f, 1.0f };
    ID3D11RenderTargetView *View = NULL;
    ID3D11Texture2D *Buffer = NULL;
    HRESULT Hr = Chain->GetBuffer(0, IID_PPV_ARGS(&Buffer));

    if (SUCCEEDED(Hr))
        Hr = Device->CreateRenderTargetView(Buffer, NULL, &View);
    if (SUCCEEDED(Hr))
    {
        Context->ClearRenderTargetView(View, Values);
        Hr = Chain->Present(Interval, 0);
        View->Release();
    }
    if (Buffer)
        Buffer->Release();
    return Hr;
}

/* A cloaked window takes frames like any other, and shows the last one when it is uncloaked */
static void TestPresents(void)
{
    static const DXGI_SWAP_EFFECT Effects[] = { DXGI_SWAP_EFFECT_SEQUENTIAL, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL };
    HMODULE Runtime = LoadLibraryW(L"d3d11.dll");
    FARPROC Entry = Runtime ? GetProcAddress(Runtime, "D3D11CreateDevice") : NULL;
    PFN_D3D11_CREATE_DEVICE Create = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(Entry);
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;
    IDXGIFactory2 *Factory = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIDevice *Dxgi = NULL;

    if (Create && FAILED(Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION,
                                &Device, NULL, &Context)))
        Create(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (Device && SUCCEEDED(Device->QueryInterface(IID_PPV_ARGS(&Dxgi))) && SUCCEEDED(Dxgi->GetAdapter(&Adapter)))
        Adapter->GetParent(IID_PPV_ARGS(&Factory));
    ok(Factory != NULL, "No Direct3D 11 device\n");
    for (UINT Index = 0; Factory && Index < ARRAYSIZE(Effects); ++Index)
    {
        const DXGI_SWAP_CHAIN_DESC1 Desc = { SIZE, SIZE, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, { 1, 0 },
                                             DXGI_USAGE_RENDER_TARGET_OUTPUT,
                                             2, DXGI_SCALING_STRETCH, Effects[Index], DXGI_ALPHA_MODE_UNSPECIFIED, 0 };
        HWND Window = CreatePopup(Red, 100, 100, NULL);
        IDXGISwapChain1 *Chain = NULL;
        HRESULT Hr = Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Chain);
        UINT Failed = 0;

        ok(Hr == S_OK, "effect %d: CreateSwapChainForHwnd returned %#lx\n", Effects[Index], Hr);
        if (Chain)
        {
            Hr = Draw(Device, Context, Chain, Green, 1);
            ok(Hr == S_OK, "effect %d: Present returned %#lx\n", Effects[Index], Hr);
            ok_window("presented", Window, 150, 150, 0, Green, TRUE);
            Cloak(Window, TRUE);
            ok_window("presented and cloaked", Window, 150, 150, DWM_CLOAKED_APP, Yellow, FALSE);
            for (UINT Frame = 0; Frame < CLOAKED_PRESENTS; ++Frame)
            {
                Hr = Draw(Device, Context, Chain, Frame == CLOAKED_PRESENTS - 1 ? Blue : Red, 1);
                if (Hr != S_OK || Chain->Present(0, DXGI_PRESENT_TEST) != S_OK)
                    ++Failed;
                DispatchAll();
            }
            ok(Failed == 0, "effect %d: %u of %u presents to the cloaked window failed\n",
               Effects[Index], Failed, CLOAKED_PRESENTS);
            ok_window("cloaked presents", Window, 150, 150, DWM_CLOAKED_APP, Yellow, FALSE);
            Cloak(Window, FALSE);
            ok_window("uncloaked after presents", Window, 150, 150, 0, Blue, TRUE);
            Hr = Draw(Device, Context, Chain, Green, 1);
            ok(Hr == S_OK, "effect %d: Present after uncloaking returned %#lx\n", Effects[Index], Hr);
            ok_window("presented again", Window, 150, 150, 0, Green, TRUE);
            Chain->Release();
            Context->ClearState();
            Context->Flush();
        }
        DestroyWindow(Window);
    }
    if (Factory) Factory->Release();
    if (Adapter) Adapter->Release();
    if (Dxgi) Dxgi->Release();
    if (Context) Context->Release();
    if (Device) Device->Release();
}

START_TEST(window_cloak)
{
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll");
    HWND Back;
    char **Argv;
    int Argc;

    SetAttribute = reinterpret_cast<decltype(SetAttribute)>(GetProcAddress(Dwm, "DwmSetWindowAttribute"));
    GetAttribute = reinterpret_cast<decltype(GetAttribute)>(GetProcAddress(Dwm, "DwmGetWindowAttribute"));
    Flush = reinterpret_cast<decltype(Flush)>(GetProcAddress(Dwm, "DwmFlush"));
    if (!SetAttribute || !GetAttribute || !Flush)
    {
        skip("No DWM functions\n");
        return;
    }
    Argc = winetest_get_mainargs(&Argv);
    if (Argc > 2)
        ExitProcess(Cloak(reinterpret_cast<HWND>(static_cast<ULONG_PTR>(_strtoui64(Argv[2], NULL, 16))), TRUE));

    Back = CreateColored(Yellow, WS_EX_TOPMOST | WS_EX_NOACTIVATE, WS_POPUP | WS_VISIBLE, 50, 50, 700, 500, NULL);
    UpdateWindow(Back);
    TestKind("popup", 0, WS_POPUP, TRUE);
    TestKind("overlapped", 0, WS_OVERLAPPEDWINDOW, TRUE);
    TestKind("layered", WS_EX_LAYERED, WS_POPUP, TRUE);
    TestKind("no redirection bitmap", WS_EX_NOREDIRECTIONBITMAP, WS_POPUP, FALSE);
    TestOwners();
    TestChild();
    TestArguments(Argv);
    TestPresents();
    DestroyWindow(Back);
}
