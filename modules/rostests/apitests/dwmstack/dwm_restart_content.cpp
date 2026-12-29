/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what windows show after the desktop compositor was started again
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define WIDL_EXPLICIT_AGGREGATE_RETURNS
#include <apitest.h>
#include <tlhelp32.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwmapi.h>

#define SIDE 100
#define WAIT_LIMIT 60000
#define BACKDROP_COLOR RGB(255, 0, 255)

typedef HRESULT (WINAPI *PFN_FLUSH)(void);
typedef HRESULT (WINAPI *PFN_IS_ENABLED)(BOOL *);
typedef HRESULT (WINAPI *PFN_SET_ATTRIBUTE)(HWND, DWORD, const void *, DWORD);
typedef LONG (NTAPI *PFN_SUSPEND)(HANDLE);

enum KIND { KindPaint, KindLayered, KindUpdate, KindUpdateProtected, KindFlip, KindCount };

static const char *const Names[KindCount] =
{
    "window that paints", "layered window that paints", "UpdateLayeredWindow", "protected UpdateLayeredWindow", "flip chain"
};

static HWND Windows[KindCount];
static HWND Hidden, Child, Backdrop;
static UINT Changes[KindCount], HiddenChanges, ChildChanges, OtherChanges, Paints[KindCount], Leaks;
static COLORREF Color, PreviousColor;
static BOOL ProtectedLost;
static PFN_FLUSH Flush;
static PFN_IS_ENABLED IsEnabled;
static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static IDXGISwapChain1 *Chain;

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    UINT Kind = 0;

    while (Kind < KindCount && Windows[Kind] != Window)
        ++Kind;
    if (Message == WM_DWMCOMPOSITIONCHANGED && Window != Backdrop)
    {
        ++*(Kind < KindCount ? &Changes[Kind] : Window == Hidden ? &HiddenChanges : &ChildChanges);
        if (WParam || LParam || InSendMessageEx(NULL) != ISMEX_NOSEND)
            ++OtherChanges;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);

        if (Kind == KindPaint || Kind == KindLayered || Window == Backdrop)
        {
            const RECT Whole = { 0, 0, SIDE, SIDE };
            HBRUSH Brush = CreateSolidBrush(Window == Backdrop ? BACKDROP_COLOR : Color);

            FillRect(Dc, &Whole, Brush);
            DeleteObject(Brush);
        }
        if (Kind < KindCount)
            ++Paints[Kind];
        EndPaint(Window, &Paint);
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static COLORREF ReadScreen(UINT Kind)
{
    HDC Screen = GetDC(NULL);
    const COLORREF Pixel = GetPixel(Screen, 100 + Kind * (SIDE + 10) + SIDE / 2, 100 + SIDE / 2);

    ReleaseDC(NULL, Screen);
    return Pixel;
}

static void Pump(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    if (ReadScreen(KindUpdateProtected) == Color)
        ++Leaks;
}

static void SetPicture(HWND Window)
{
    const BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), SIDE, SIDE, 1, 32, BI_RGB } };
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    POINT Origin = { 0, 0 };
    SIZE Size = { SIDE, SIDE };
    HDC Dc = CreateCompatibleDC(NULL);
    DWORD *Pixels = NULL;
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, reinterpret_cast<void **>(&Pixels), NULL, 0);
    HGDIOBJ Previous = SelectObject(Dc, Bitmap);

    for (UINT Index = 0; Pixels && Index < SIDE * SIDE; ++Index)
        Pixels[Index] = 0xff000000 | GetRValue(Color) << 16 | GetGValue(Color) << 8 | GetBValue(Color);
    ok(UpdateLayeredWindow(Window, NULL, NULL, &Size, Dc, &Origin, 0, &Blend, ULW_ALPHA), "UpdateLayeredWindow failed with %lu\n",
       GetLastError());
    SelectObject(Dc, Previous);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

static void Present(void)
{
    const float Clear[4] = { GetRValue(Color) / 255.0f, GetGValue(Color) / 255.0f, GetBValue(Color) / 255.0f, 1 };
    ID3D11RenderTargetView *View = NULL;
    ID3D11Texture2D *Buffer = NULL;

    if (!Chain)
        return;
    if (SUCCEEDED(Chain->GetBuffer(0, IID_PPV_ARGS(&Buffer))) && SUCCEEDED(Device->CreateRenderTargetView(Buffer, NULL, &View)))
        Context->ClearRenderTargetView(View, Clear);
    if (View)
        View->Release();
    if (Buffer)
        Buffer->Release();
    ok(Chain->Present(0, 0) == S_OK, "Present failed\n");
}

static void Draw(COLORREF NewColor)
{
    PreviousColor = Color;
    Color = NewColor;
    InvalidateRect(Windows[KindPaint], NULL, FALSE);
    InvalidateRect(Windows[KindLayered], NULL, FALSE);
    SetPicture(Windows[KindUpdate]);
    SetPicture(Windows[KindUpdateProtected]);
    ProtectedLost = FALSE;
    Present();
    Pump();
}

/* Windows 11 can lose the last frame that a flip chain presents while no compositor runs, and shows the one before it */
static void Check(const char *Step, BOOL MayLoseFrame)
{
    Pump();
    for (UINT Kind = 0; Kind < KindCount; ++Kind)
    {
        const COLORREF Expected = Kind == KindUpdateProtected ? RGB(0, 0, 0) : Color;
        const COLORREF Pixel = ReadScreen(Kind);

        if (Kind == KindFlip && !Chain)
            continue;
        /* Reads of a protected window without a picture show what is beneath on Windows 11 */
        ok(Pixel == Expected || (MayLoseFrame && Kind == KindFlip && Pixel == PreviousColor) ||
           (ProtectedLost && Kind == KindUpdateProtected && Pixel == BACKDROP_COLOR),
           "%s, %s: the screen shows %06lx, expected %06lx\n", Step, Names[Kind], Pixel, Expected);
    }
    ok(Leaks == 0, "%s: %u reads returned the content of the protected window\n", Step, Leaks);
}

/* The picture of a protected layered window ends with the compositor, so no later compositor can show it unprotected */
static void CheckProtectedLost(void)
{
    COLORREF Pixel;

    ok(SetWindowDisplayAffinity(Windows[KindUpdateProtected], WDA_NONE), "SetWindowDisplayAffinity failed with %lu\n",
       GetLastError());
    ok(Flush() == S_OK && Flush() == S_OK, "DwmFlush failed\n");
    Pixel = ReadScreen(KindUpdateProtected);
    ok(Pixel == BACKDROP_COLOR, "the screen shows %06lx in the window that was protected, expected %06lx\n", Pixel, BACKDROP_COLOR);
    ok(SetWindowDisplayAffinity(Windows[KindUpdateProtected], WDA_MONITOR), "SetWindowDisplayAffinity failed with %lu\n",
       GetLastError());
}

static DWORD FindCompositor(DWORD Excluded)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD Found = 0, Session, Own = 0;

    ProcessIdToSessionId(GetCurrentProcessId(), &Own);
    for (BOOL More = Process32FirstW(Snapshot, &Entry); More && !Found; More = Process32NextW(Snapshot, &Entry))
    {
        if (!_wcsicmp(Entry.szExeFile, L"dwm.exe") && Entry.th32ProcessID != Excluded &&
            ProcessIdToSessionId(Entry.th32ProcessID, &Session) && Session == Own)
            Found = Entry.th32ProcessID;
    }
    CloseHandle(Snapshot);
    return Found;
}

static DWORD WINAPI ReadWindow(LPVOID Started)
{
    HDC Dc = GetDC(Windows[KindFlip]);

    SetEvent(Started);
    const COLORREF Pixel = GetPixel(Dc, SIDE / 2, SIDE / 2);
    ReleaseDC(Windows[KindFlip], Dc);
    return Pixel != CLR_INVALID;
}

static DWORD WINAPI PrintFlipWindow(LPVOID Started)
{
    HDC Screen = GetDC(NULL), Dc = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, SIDE, SIDE);
    HGDIOBJ Previous = SelectObject(Dc, Bitmap);

    SetEvent(Started);
    PrintWindow(Windows[KindFlip], Dc, PW_RENDERFULLCONTENT);
    SelectObject(Dc, Previous);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    ReleaseDC(NULL, Screen);
    return TRUE;
}

static DWORD WINAPI ReadProtected(LPVOID Started)
{
    SetEvent(Started);
    return ReadScreen(KindUpdateProtected) != Color;
}

/* The reads start while the compositor cannot answer them, and it ends before it does */
static void EndDuringReads(const char *Step, HANDLE Process)
{
    static const LPTHREAD_START_ROUTINE Reads[] = { ReadWindow, PrintFlipWindow, ReadProtected };
    PFN_SUSPEND Suspend = reinterpret_cast<PFN_SUSPEND>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtSuspendProcess"));
    HANDLE Threads[ARRAYSIZE(Reads)], Started[ARRAYSIZE(Reads)];
    const ULONGLONG Start = GetTickCount64();
    DWORD Wait, Result;

    ok(Suspend(Process) >= 0, "%s: NtSuspendProcess failed\n", Step);
    for (UINT Index = 0; Index < ARRAYSIZE(Reads); ++Index)
    {
        Started[Index] = CreateEventW(NULL, TRUE, FALSE, NULL);
        Threads[Index] = CreateThread(NULL, 0, Reads[Index], Started[Index], 0, NULL);
    }
    WaitForMultipleObjects(ARRAYSIZE(Started), Started, TRUE, WAIT_LIMIT);
    ok(TerminateProcess(Process, 1), "%s: TerminateProcess failed with %lu\n", Step, GetLastError());
    do
    {
        MSG Message;

        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        Wait = WaitForMultipleObjects(ARRAYSIZE(Threads), Threads, TRUE, 0);
        if (Wait == WAIT_TIMEOUT)
            MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
    } while (Wait == WAIT_TIMEOUT && GetTickCount64() - Start < WAIT_LIMIT);
    for (UINT Index = 0; Index < ARRAYSIZE(Reads); ++Index)
    {
        ok(GetExitCodeThread(Threads[Index], &Result) && Result == TRUE, "%s: read %u returned %lu\n", Step, Index, Result);
        CloseHandle(Threads[Index]);
        CloseHandle(Started[Index]);
    }
}

static HANDLE OpenCompositor(void)
{
    TOKEN_PRIVILEGES Privileges = { 1 };
    HANDLE Token;

    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
    {
        Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        if (LookupPrivilegeValueW(NULL, L"SeDebugPrivilege", &Privileges.Privileges[0].Luid))
            AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL);
        CloseHandle(Token);
    }
    return OpenProcess(PROCESS_TERMINATE | PROCESS_SUSPEND_RESUME | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, FindCompositor(0));
}

/* One message tells that composition stopped, one that it runs again */
static BOOL HasAllChanges(void)
{
    UINT Count = HiddenChanges;

    for (UINT Kind = 0; Kind < KindCount; ++Kind)
        Count = min(Count, Changes[Kind]);
    return Count >= 2;
}

static BOOL Restart(const char *Step, UINT Frames, BOOL DuringReads)
{
    HANDLE Process = OpenCompositor();
    const DWORD Old = Process ? GetProcessId(Process) : 0;
    const ULONGLONG Start = GetTickCount64();
    BOOL Enabled = FALSE;

    ok(Process != NULL, "%s: OpenProcess failed with %lu\n", Step, GetLastError());
    if (!Process)
        return FALSE;
    ZeroMemory(Changes, sizeof(Changes));
    ZeroMemory(Paints, sizeof(Paints));
    HiddenChanges = ChildChanges = OtherChanges = 0;
    if (DuringReads)
        EndDuringReads(Step, Process);
    else
        ok(TerminateProcess(Process, 1), "%s: TerminateProcess failed with %lu\n", Step, GetLastError());
    ok(WaitForSingleObject(Process, WAIT_LIMIT) == WAIT_OBJECT_0, "%s: dwm.exe did not end\n", Step);
    CloseHandle(Process);
    ProtectedLost = TRUE;
    while (Frames--)
        Draw(Frames % 2 ? RGB(255, 255, 0) : RGB(0, 0, 255));
    /* The limit only ends the test when no compositor or no message comes */
    while (!(Enabled && HasAllChanges()) && GetTickCount64() - Start < WAIT_LIMIT)
    {
        Pump();
        Enabled = FindCompositor(Old) && SUCCEEDED(IsEnabled(&Enabled)) && Enabled && Flush() == S_OK;
        if (!Enabled || !HasAllChanges())
            MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
    }
    ok(Enabled, "%s: the desktop is not composed again\n", Step);
    Pump();
    ok(Flush() == S_OK && Flush() == S_OK, "%s: DwmFlush failed\n", Step);
    Pump();
    trace("%s: composed after %lu ms\n", Step, static_cast<DWORD>(GetTickCount64() - Start));
    for (UINT Kind = 0; Kind < KindCount; ++Kind)
        ok(Changes[Kind] == 2, "%s, %s: WM_DWMCOMPOSITIONCHANGED came %u times\n", Step, Names[Kind], Changes[Kind]);
    ok(HiddenChanges == 2, "%s: WM_DWMCOMPOSITIONCHANGED came %u times to the hidden window\n", Step, HiddenChanges);
    ok(ChildChanges == 0, "%s: WM_DWMCOMPOSITIONCHANGED came %u times to the child window\n", Step, ChildChanges);
    ok(OtherChanges == 0, "%s: %u messages were sent or had parameters\n", Step, OtherChanges);
    ok(Paints[KindPaint] != 0, "%s: no WM_PAINT\n", Step);
    return Enabled;
}

static void CreateChain(void)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGIFactory2 *Factory = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIDevice *Dxgi = NULL;

    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
                                 &Device, NULL, &Context)))
        D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
                          &Device, NULL, &Context);
    if (Device && SUCCEEDED(Device->QueryInterface(IID_PPV_ARGS(&Dxgi))) && SUCCEEDED(Dxgi->GetAdapter(&Adapter)))
        Adapter->GetParent(IID_PPV_ARGS(&Factory));
    Desc.Width = Desc.Height = SIDE;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    if (Factory)
        ok(Factory->CreateSwapChainForHwnd(Device, Windows[KindFlip], &Desc, NULL, NULL, &Chain) == S_OK, "no flip chain\n");
    else
        skip("No Direct3D 11 device\n");
    if (Factory)
        Factory->Release();
    if (Adapter)
        Adapter->Release();
    if (Dxgi)
        Dxgi->Release();
}

START_TEST(dwm_restart_content)
{
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll");
    PFN_SET_ATTRIBUTE SetAttribute = reinterpret_cast<PFN_SET_ATTRIBUTE>(GetProcAddress(Dwm, "DwmSetWindowAttribute"));
    const BOOL NoTransition = TRUE;
    WNDCLASSW Class = {};
    HANDLE Process = OpenCompositor();

    Flush = reinterpret_cast<PFN_FLUSH>(GetProcAddress(Dwm, "DwmFlush"));
    IsEnabled = reinterpret_cast<PFN_IS_ENABLED>(GetProcAddress(Dwm, "DwmIsCompositionEnabled"));
    if (!Process)
    {
        skip("dwm.exe cannot be opened (error %lu)\n", GetLastError());
        return;
    }
    CloseHandle(Process);
    Class.lpfnWndProc = WindowProc;
    Class.lpszClassName = L"DwmRestartContent";
    RegisterClassW(&Class);
    Backdrop = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmRestartContent", L"", WS_POPUP,
                               100 + KindUpdateProtected * (SIDE + 10), 100, SIDE, SIDE, NULL, NULL, NULL, NULL);
    ok(Backdrop != NULL, "no window\n");
    SetAttribute(Backdrop, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    ShowWindow(Backdrop, SW_SHOWNOACTIVATE);
    for (UINT Kind = 0; Kind < KindCount; ++Kind)
    {
        const DWORD Layered = Kind == KindLayered || Kind == KindUpdate || Kind == KindUpdateProtected ? WS_EX_LAYERED : 0;

        Windows[Kind] = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | Layered, L"DwmRestartContent", L"", WS_POPUP,
                                        100 + Kind * (SIDE + 10), 100, SIDE, SIDE, NULL, NULL, NULL, NULL);
        SetAttribute(Windows[Kind], DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    }
    SetLayeredWindowAttributes(Windows[KindLayered], 0, 255, LWA_ALPHA);
    ok(SetWindowDisplayAffinity(Windows[KindUpdateProtected], WDA_MONITOR), "SetWindowDisplayAffinity failed with %lu\n",
       GetLastError());
    Hidden = CreateWindowExW(WS_EX_TOOLWINDOW, L"DwmRestartContent", L"", WS_POPUP, 0, 0, SIDE, SIDE, NULL, NULL, NULL, NULL);
    Child = CreateWindowExW(0, L"DwmRestartContent", L"", WS_CHILD, 0, 0, 5, 5, Windows[KindPaint], NULL, NULL, NULL);
    ok(Hidden != NULL && Child != NULL, "no window\n");
    CreateChain();
    for (UINT Kind = 0; Kind < KindCount; ++Kind)
        ShowWindow(Windows[Kind], SW_SHOWNOACTIVATE);

    Draw(RGB(255, 0, 0));
    ok(Flush() == S_OK && Flush() == S_OK, "DwmFlush failed\n");
    Check("before", FALSE);
    if (Restart("first restart", 0, FALSE))
    {
        Check("first restart", FALSE);
        if (Restart("second restart", 0, FALSE))
        {
            Check("second restart", FALSE);
            CheckProtectedLost();
            if (Restart("drawn while it was away", 5, FALSE))
            {
                Check("drawn while it was away", TRUE);
                Draw(RGB(0, 255, 0));
                ok(Flush() == S_OK && Flush() == S_OK, "DwmFlush failed\n");
                Check("drawn again", FALSE);
                if (Restart("during reads", 0, TRUE))
                    Check("during reads", FALSE);
            }
        }
    }

    if (Chain)
        Chain->Release();
    if (Context)
        Context->Release();
    if (Device)
        Device->Release();
    for (UINT Kind = 0; Kind < KindCount; ++Kind)
        DestroyWindow(Windows[Kind]);
    DestroyWindow(Hidden);
    DestroyWindow(Backdrop);
}
