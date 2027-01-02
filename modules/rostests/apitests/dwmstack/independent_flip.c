/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check independent flip observations across desktop changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <d3d11.h>
#include <dxgi1_4.h>
#include <dwmapi.h>
#include <libernt/dwmflip.h>
#include <apitest_dwmcall.h>

static DWM_FLIP_STATS Active;
static HWND Window;
static IDXGISwapChain *Chain;
static ID3D11DeviceContext *Context;
static ID3D11RenderTargetView *View;
static BOOL MenuSeen;
static BOOL RequireLatch;
static HANDLE Credit;
static COLORREF Latest;
static ULONG Pictures;

static DWM_FLIP_STATS
Observe(void)
{
    DWM_FLIP_QUERY Query = {0};
    Query.Exchange.StructSize = sizeof(Query.Exchange);
    Query.Exchange.Action = DWM_DX_SURFACE_FLIP_STATS;
    if (CallCompositor((ULONG_PTR)&Query, W32kDwmDxSurface) != 0)
        ZeroMemory(&Query, sizeof(Query));
    return Query.Stats;
}

static void
DrawInterval(UINT Flags, UINT Interval)
{
    FLOAT Color[4] = {0, 0, 0, 1};
    UINT Count, Before;
    ++Pictures;
    Color[Pictures % 3] = 1;
    Latest = RGB((BYTE)(Color[0] * 255), (BYTE)(Color[1] * 255), (BYTE)(Color[2] * 255));
    ok_hr(IDXGISwapChain_GetLastPresentCount(Chain, &Before), S_OK);
    ID3D11DeviceContext_ClearRenderTargetView(Context, View, Color);
    ok_hr(IDXGISwapChain_Present(Chain, Interval, Flags), S_OK);
    if (Credit)
        ok(WaitForSingleObject(Credit, INFINITE) == WAIT_OBJECT_0, "Frame credit failed\n");
    ok_hr(IDXGISwapChain_GetLastPresentCount(Chain, &Count), S_OK);
    ok(Count == Before + 1, "Present count %u after %u\n", Count, Before);
}

static void
Draw(UINT Flags)
{
    DrawInterval(Flags, 1);
}

static void
CheckPixel(const char *Event, COLORREF Expected)
{
    HDC Screen = GetDC(NULL);
    COLORREF Pixel = GetPixel(Screen, GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 2);
    ReleaseDC(NULL, Screen);
    ok(Pixel == Expected, "%s: pixel %lx expected %lx\n", Event, Pixel, Expected);
}

static void
Replacement(void)
{
    DWM_FLIP_STATS Before, After;
    HWND Desktop = GetDesktopWindow();
    UINT Held;

    Before = Observe();
    /* The third frame needs the buffer on the screen, which returns only when DWM composes */
    Held = Before.Scanout ? 2 : 8;
    if (RequireLatch) ok(Before.Scanout, "Missing initial grant\n");
    ok(SetPropW(Desktop, DWM_PROP_COMPOSITION_HOLD, ULongToHandle(GetTickCount() | 1)), "Cannot hold composition\n");
    for (UINT i = 0; i < 8; ++i)
    {
        if (i == Held) RemovePropW(Desktop, DWM_PROP_COMPOSITION_HOLD);
        DrawInterval(0, 0);
        if (Credit) ok(WaitForSingleObject(Credit, 0) == WAIT_TIMEOUT, "Duplicate credit %u\n", i);
        After = Observe();
        ok(!After.Scanout && After.Latches == Before.Latches, "Zero interval armed flip %u\n", i);
        if (Before.Scanout && i < Held)
        {
            /* Under a hold the flush returns at once, without one it waits until DWM has composed */
            ok_hr(DwmFlush(), S_OK);
            After = Observe();
            ok(After.Presented == Before.Presented, "Composition advanced during hold %u\n", i);
        }
    }
    RemovePropW(Desktop, DWM_PROP_COMPOSITION_HOLD);
    ok_hr(DwmFlush(), S_OK);
    After = Observe();
    ok(After.Presented > Before.Presented && After.Latches == Before.Latches, "Replacement was not composed\n");
    if (Before.Scanout)
    {
        ok(After.Fallbacks == Before.Fallbacks, "Zero interval offered to the display\n");
        ok(After.EventRevocations > Before.EventRevocations, "Scanout grant not withdrawn\n");
    }
    CheckPixel("replacement", Latest);
    ok_hr(DwmFlush(), S_OK);
    Draw(0);
    ok_hr(DwmFlush(), S_OK);
    Before = Observe();
    DrawInterval(0, 0);
    ok_hr(DwmFlush(), S_OK);
    After = Observe();
    ok(After.Latches == Before.Latches && After.Presented > Before.Presented, "Interval zero was not composed\n");
    Draw(0);
    ok_hr(DwmFlush(), S_OK);
    Active = Observe();
    ok(Active.Latches == After.Latches + !!After.Scanout, "Unexpected restart latch count\n");
    ok((Active.Presented == After.Presented) == !!After.Scanout, "Unexpected restart composition\n");
}

static BOOL
Promote(const char *Event, BOOL Submit)
{
    DWM_FLIP_STATS After;
    CURSORINFO Pointer = {sizeof(Pointer)};

    if (Submit)
    {
        Draw(0);
    }
    ok_hr(DwmFlush(), S_OK);
    After = Observe();
    GetCursorInfo(&Pointer);
    ok(After.Nominations && After.Grants > Active.Grants && After.Window == (ULONG_PTR)Window,
       "%s: never nominated or not granted, nominations %I64u grants %I64u revoked %I64u window %I64x expected %p, "
       "foreground %p, pointer %p flags %lx\n",
       Event, After.Nominations, After.Grants, After.Revocations, After.Window, Window, GetForegroundWindow(),
       Pointer.hCursor, Pointer.flags);
    if (RequireLatch)
        ok(After.Scanout, "%s: no scanout grant\n", Event);
    if (After.Scanout)
    {
        DWM_FLIP_STATS Prior = After;
        DXGI_FRAME_STATISTICS Stats;
        UINT Count = 0;
        HRESULT Hr;
        ok_hr(IDXGISwapChain_GetLastPresentCount(Chain, &Count), S_OK);
        ok_hr(IDXGISwapChain_Present(Chain, 1, DXGI_PRESENT_TEST), S_OK);
        if (Credit)
            ok(WaitForSingleObject(Credit, 0) == WAIT_TIMEOUT, "TEST changed the credit\n");
        for (UINT i = 0; i < 4; ++i)
            Draw(i == 1 ? DXGI_PRESENT_DO_NOT_WAIT : 0);
        Hr = IDXGISwapChain_GetFrameStatistics(Chain, &Stats);
        if (Hr == DXGI_ERROR_FRAME_STATISTICS_DISJOINT)
            Hr = IDXGISwapChain_GetFrameStatistics(Chain, &Stats);
        ok_hr(Hr, S_OK);
        ok(Stats.PresentCount == Count + 4, "Latched count %u after %u\n", Stats.PresentCount, Count);
        ok_hr(DwmFlush(), S_OK);
        After = Observe();
        ok(After.Latches == Prior.Latches + 4 && After.Scanout, "%s: %I64u latches after %I64u\n",
           Event, After.Latches, Prior.Latches);
        ok(After.Presented == Prior.Presented, "%s: DWM composed while granted\n", Event);
        ok(After.Fallbacks == Prior.Fallbacks, "%s: unexpected fallback\n", Event);
    }
    Active = After;
    return After.Window == (ULONG_PTR)Window;
}

static void
Blocked(const char *Event)
{
    DWM_FLIP_STATS Seen = Observe();

    ok(!Seen.Window && Seen.EventRevocations > Active.EventRevocations, "%s: event did not revoke before flush\n", Event);
    ok_hr(DwmFlush(), S_OK);
    Seen = Observe();
    ok(!Seen.Window && Seen.RevokedAt < Seen.Presented, "%s: revoked at %I64u, presented %I64u, window %I64x\n",
       Event, Seen.RevokedAt, Seen.Presented, Seen.Window);
    ok(!Seen.Scanout, "%s: kernel grant survived\n", Event);
    if (!strcmp(Event, "full occlusion"))
        CheckPixel(Event, RGB(255,255,255));
    else if (strcmp(Event, "owner hidden") && strcmp(Event, "mode change"))
        CheckPixel(Event, Latest);
}

static LRESULT CALLBACK
OwnerProc(HWND Wnd, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_ENTERIDLE && WParam == MSGF_MENU)
    {
        MenuSeen = TRUE;
        ok(IsWindowVisible((HWND)LParam), "Menu not visible\n");
        Blocked("popup menu");
        EndMenu();
        return 0;
    }
    if (Message == WM_SETCURSOR)
    {
        SetCursor(NULL);
        return TRUE;
    }
    return DefWindowProcW(Wnd, Message, WParam, LParam);
}

static void
Overlaps(int Width, int Height)
{
    HWND Cover = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"STATIC", NULL, WS_POPUP | SS_WHITERECT,
                                 20, 20, 100, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    HMENU Menu = CreatePopupMenu();
    HMODULE Controls = LoadLibraryW(L"comctl32.dll");
    HWND Tip;
    TOOLINFOW Tool = {TTTOOLINFOW_V2_SIZE};
    HDC Screen;

    ok(Cover != NULL, "Notification creation failed\n");
    if (Cover)
    {
        ShowWindow(Cover, SW_SHOWNOACTIVATE);
        UpdateWindow(Cover);
        Blocked("notification");
        Screen = GetDC(NULL);
        ok(GetPixel(Screen, 48, 48) == RGB(255,255,255), "Notification missing\n");
        ReleaseDC(NULL, Screen);
        ShowWindow(Cover, SW_HIDE);
        Promote("notification hidden", FALSE);
        ok(SetWindowPos(Cover, HWND_TOPMOST, 0, 0, Width, Height, SWP_SHOWWINDOW | SWP_NOACTIVATE), "Cover failed\n");
        UpdateWindow(Cover);
        Blocked("full occlusion");
        ShowWindow(Cover, SW_HIDE);
        Promote("occlusion ended", FALSE);
        ok(SetWindowPos(Cover, Window, 20, 20, 100, 100, SWP_SHOWWINDOW | SWP_NOACTIVATE), "Background failed\n");
        UpdateWindow(Cover);
        ok_hr(DwmFlush(), S_OK);
        Active = Observe();
        ok(Active.Window == (ULONG_PTR)Window, "Background window blocked eligibility\n");
        SetForegroundWindow(Cover);
        ok(GetForegroundWindow() == Cover, "Focus did not leave the owner\n");
        Blocked("activation");
        SetForegroundWindow(Window);
        SetWindowPos(Window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        Promote("foreground restored", FALSE);
        SetWindowPos(Cover, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        Blocked("stacking");
        DestroyWindow(Cover);
        Promote("cover destroyed", FALSE);
    }

    ok(Menu && AppendMenuW(Menu, MF_STRING, 1, L"Item"), "Menu creation failed\n");
    if (Menu)
    {
        TrackPopupMenu(Menu, TPM_RETURNCMD, 50, 50, 0, Window, NULL);
        ok(MenuSeen, "Popup menu never shown\n");
        DestroyMenu(Menu);
        Promote("menu dismissed", FALSE);
    }

    Tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_ALWAYSTIP,
                          0, 0, 0, 0, Window, NULL, GetModuleHandleW(NULL), NULL);
    ok(Tip != NULL, "Tooltip creation failed %lu\n", GetLastError());
    if (Tip)
    {
        Tool.hwnd = Window;
        Tool.uFlags = TTF_TRACK | TTF_ABSOLUTE;
        Tool.uId = 1;
        Tool.lpszText = L"Tip";
        ok(SendMessageW(Tip, TTM_ADDTOOLW, 0, (LPARAM)&Tool), "No tool\n");
        SendMessageW(Tip, TTM_TRACKPOSITION, 0, MAKELPARAM(40, 40));
        SendMessageW(Tip, TTM_TRACKACTIVATE, TRUE, (LPARAM)&Tool);
        ok(IsWindowVisible(Tip), "Tooltip hidden\n");
        Blocked("tooltip");
        SendMessageW(Tip, TTM_TRACKACTIVATE, FALSE, (LPARAM)&Tool);
        DestroyWindow(Tip);
        Promote("tooltip dismissed", FALSE);
    }
    if (Controls) FreeLibrary(Controls);
}

static void
Events(int Width, int Height)
{
    HDC Screen;
    DWM_FLIP_STATS Seen;
    DWM_DX_SURFACE_EXCHANGE Fake = {0};
    Fake.StructSize = sizeof(Fake);
    Fake.Action = DWM_DX_SURFACE_NOMINATE;
    Fake.Window = (ULONG_PTR)Window;
    ok(CallCompositor((ULONG_PTR)&Fake, W32kDwmDxSurface) == (LONG)0xc0000022, "Producer nomination accepted\n");
    ok(SetWindowPos(Window, NULL, 1, 0, Width, Height, SWP_NOZORDER), "Move failed\n");
    Blocked("move");
    ok(MoveWindow(Window, 0, 0, Width, Height, TRUE), "Restoring position failed\n");
    Promote("move back", FALSE);
    ok(MoveWindow(Window, 0, 0, Width - 1, Height, TRUE), "Resize failed\n");
    ok(RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW), "Resize paint failed\n");
    Blocked("resize");
    ok(MoveWindow(Window, 0, 0, Width, Height, TRUE), "Restoring size failed\n");
    ok(RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW), "Restore paint failed\n");
    Promote("resize back", FALSE);
    Overlaps(Width, Height);
    if (Active.SoftwarePointer)
    {
        /* Without any mouse input since the start the pointer is suppressed */
        mouse_event(MOUSEEVENTF_MOVE, 1, 0, 0, 0);
        SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_ARROW));
        Seen = Observe();
        ok(!Seen.Window && Seen.Pointers > Active.Pointers && Seen.EventRevocations > Active.EventRevocations,
           "Software pointer did not revoke: window %I64x, pointers %I64u after %I64u, revocations %I64u after %I64u\n",
           Seen.Window, Seen.Pointers, Active.Pointers, Seen.EventRevocations, Active.EventRevocations);
        SetCursor(NULL);
        Promote("pointer hidden", TRUE);
    }
    else
        skip("Hardware pointer\n");
    Screen = GetDC(NULL);
    ok(GetPixel(Screen, Width / 2, Height / 2) == Latest, "Composed capture missing\n");
    ReleaseDC(NULL, Screen);
    Seen = Observe();
    ok(Seen.Captures > Active.Captures && Seen.EventRevocations > Active.EventRevocations, "Capture did not revoke\n");
    Promote("capture done", TRUE);
}

static void
ModeChange(void)
{
    DEVMODEW Original = {0}, Mode = {0};
    LONG Result;

    Original.dmSize = sizeof(Original);
    if (!EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Original))
    {
        ok(0, "No current display mode\n");
        return;
    }
    Mode.dmSize = sizeof(Mode);
    for (DWORD i = 0; ; ++i)
    {
        if (!EnumDisplaySettingsW(NULL, i, &Mode))
        {
            skip("No alternate resolution at %lu bpp for %lux%lu\n", Original.dmBitsPerPel,
                 Original.dmPelsWidth, Original.dmPelsHeight);
            return;
        }
        if (Mode.dmBitsPerPel == Original.dmBitsPerPel && Mode.dmDisplayOrientation == Original.dmDisplayOrientation &&
            (Mode.dmPelsWidth != Original.dmPelsWidth || Mode.dmPelsHeight != Original.dmPelsHeight) &&
            ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_TEST, NULL) == DISP_CHANGE_SUCCESSFUL)
            break;
    }
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_FULLSCREEN, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "Changing to %lux%lu failed %ld\n", Mode.dmPelsWidth, Mode.dmPelsHeight, Result);
    if (Result != DISP_CHANGE_SUCCESSFUL)
        return;
    Blocked("mode change");
    Result = ChangeDisplaySettingsExW(NULL, &Original, NULL, CDS_FULLSCREEN, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "Restore failed %ld\n", Result);
    if (Result == DISP_CHANGE_SUCCESSFUL)
    {
        SetWindowPos(Window, HWND_TOPMOST, 0, 0, Original.dmPelsWidth, Original.dmPelsHeight, 0);
        SetForegroundWindow(Window);
        SetCursor(NULL);
        Promote("mode restored", TRUE);
    }
}

static BOOL CALLBACK
FindOther(HMONITOR Monitor, HDC Dc, RECT *Rect, LPARAM Param)
{
    if (Rect->left || Rect->top) *(RECT *)Param = *Rect;
    return TRUE;
}

static void
Resize(UINT Width, UINT Height)
{
    ID3D11Device *Device;
    ID3D11Texture2D *Buffer = NULL;

    ID3D11DeviceContext_GetDevice(Context, &Device);
    ID3D11RenderTargetView_Release(View);
    View = NULL;
    ok_hr(IDXGISwapChain_ResizeBuffers(Chain, 0, Width, Height, DXGI_FORMAT_UNKNOWN,
                                       DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT), S_OK);
    ok_hr(IDXGISwapChain_GetBuffer(Chain, 0, &IID_ID3D11Texture2D, (void **)&Buffer), S_OK);
    if (Buffer)
    {
        ok_hr(ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Buffer, NULL, &View), S_OK);
        ID3D11Texture2D_Release(Buffer);
    }
    ID3D11Device_Release(Device);
}

static void
OtherDisplay(int Width, int Height)
{
    RECT Other = {0};
    EnumDisplayMonitors(NULL, NULL, FindOther, (LPARAM)&Other);
    if (IsRectEmpty(&Other))
    {
        skip("Only one display\n");
        return;
    }
    for (UINT i = 0; i < 2 && View; ++i)
    {
        int NewWidth = i ? Width : Other.right - Other.left, NewHeight = i ? Height : Other.bottom - Other.top;
        SetWindowPos(Window, HWND_TOPMOST, i ? 0 : Other.left, i ? 0 : Other.top, NewWidth, NewHeight, 0);
        for (UINT k = 0; k < 4; ++k)
            DrawInterval(0, !(k & 1));
        Resize(NewWidth, NewHeight);
        for (UINT k = 0; k < 4 && View; ++k)
            Draw(0);
    }
    SetForegroundWindow(Window);
    if (View) Promote("returned from the other display", TRUE);
}

static void
ExitOwner(void)
{
    STARTUPINFOW Start = {sizeof(Start)};
    PROCESS_INFORMATION Process;
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 64];
    DWORD Result = 1;
    DWM_FLIP_STATS Before, After;
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wsprintfW(Command, L"\"%s\" independent_flip child", Path);
    Start.dwFlags = STARTF_USESTDHANDLES;
    Start.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Start.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    Start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    /* Started while this process is in the foreground, so that it may take the foreground when the owner is hidden */
    if (!CreateProcessW(Path, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, NULL, &Start, &Process))
    {
        ok(0, "Owner process failed %lu\n", GetLastError());
        return;
    }
    ShowWindow(Window, SW_HIDE);
    Blocked("owner hidden");
    Before = Observe();
    ResumeThread(Process.hThread);
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Result);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    ok_hr(DwmFlush(), S_OK);
    After = Observe();
    ok(!Result && After.Grants > Before.Grants && After.EventRevocations > Before.EventRevocations && !After.Window,
       "Exit result %lu, grants %I64u, revocations %I64u, window %I64x\n", Result, After.Grants, After.Revocations, After.Window);
}

/* The shell raises and lowers its taskbars on its own time when a window stops or starts to fill the screen */
static BOOL CALLBACK
ShowTaskbar(HWND Taskbar, LPARAM Show)
{
    WCHAR Name[32];

    if (GetClassNameW(Taskbar, Name, ARRAYSIZE(Name)) &&
        (!lstrcmpW(Name, L"Shell_TrayWnd") || !lstrcmpW(Name, L"Shell_SecondaryTrayWnd")))
    {
        ShowWindow(Taskbar, Show ? SW_SHOWNA : SW_HIDE);
        ok(IsWindowVisible(Taskbar) == Show, "Taskbar %p visible %d\n", Taskbar, IsWindowVisible(Taskbar));
    }
    return TRUE;
}

START_TEST(independent_flip)
{
    WNDCLASSW Class = {0};
    DXGI_SWAP_CHAIN_DESC Desc = {0};
    ID3D11Device *Device = NULL;
    ID3D11Texture2D *Buffer = NULL;
    int Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);
    char **Args;
    BOOL Child = winetest_get_mainargs(&Args) > 2 && !strcmp(Args[2], "child");
    HCURSOR Old;
    HRESULT Hr;

    RequireLatch = !Child && winetest_get_mainargs(&Args) > 2 && !strcmp(Args[2], "mock");
    RealExtEscape = FindExtEscape();
    ok(RealExtEscape != NULL, "No compositor exchange\n");
    if (!RealExtEscape) return;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = OwnerProc;
    Class.lpszClassName = L"FlipObserver";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | (Child ? WS_EX_NOREDIRECTIONBITMAP : 0),
                             Class.lpszClassName, NULL, WS_POPUP | WS_VISIBLE,
                             0, 0, Width, Height, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "Window creation failed\n");
    if (!Window) return;
    SetForegroundWindow(Window);
    UpdateWindow(Window);
    Old = SetCursor(NULL);
    Desc.BufferDesc.Width = Width;
    Desc.BufferDesc.Height = Height;
    Desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    if (RequireLatch && winetest_get_mainargs(&Args) > 3)
        Desc.BufferDesc.Format = !strcmp(Args[3], "rgba") ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R10G10B10A2_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 3;
    Desc.OutputWindow = Window;
    Desc.Windowed = TRUE;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    Desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    Hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION,
                                       &Desc, &Chain, &Device, NULL, &Context);
    ok_hr(Hr, S_OK);
    if (SUCCEEDED(Hr))
    {
        IDXGISwapChain2 *Chain2 = NULL;
        ok_hr(IDXGISwapChain_QueryInterface(Chain, &IID_IDXGISwapChain2, (void **)&Chain2), S_OK);
        if (Chain2)
        {
            Credit = IDXGISwapChain2_GetFrameLatencyWaitableObject(Chain2);
            ok(Credit && WaitForSingleObject(Credit, 0) == WAIT_OBJECT_0, "Missing initial credit\n");
            IDXGISwapChain2_Release(Chain2);
        }
        ok_hr(IDXGISwapChain_GetBuffer(Chain, 0, &IID_ID3D11Texture2D, (void **)&Buffer), S_OK);
        if (Buffer)
        {
            ok_hr(ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Buffer, NULL, &View), S_OK);
            ID3D11Texture2D_Release(Buffer);
        }
        if (View && Desc.BufferDesc.Format != DXGI_FORMAT_B8G8R8A8_UNORM)
        {
            Promote("plane zero", TRUE);
            CheckPixel("retained SDR", Latest);
            ok_hr(DwmFlush(), S_OK);
            if (Desc.BufferDesc.Format == DXGI_FORMAT_R10G10B10A2_UNORM)
            {
                IDXGISwapChain3 *Chain3 = NULL;
                ok_hr(IDXGISwapChain_QueryInterface(Chain, &IID_IDXGISwapChain3, (void **)&Chain3), S_OK);
                if (Chain3)
                {
                    ok_hr(IDXGISwapChain3_SetColorSpace1(Chain3, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020), S_OK);
                    DWM_FLIP_STATS Prior = Observe();
                    Draw(0);
                    ok_hr(DwmFlush(), S_OK);
                    DWM_FLIP_STATS After = Observe();
                    ok(!After.Scanout && After.Latches == Prior.Latches && After.Presented > Prior.Presented,
                       "HDR frame was not composed\n");
                    IDXGISwapChain3_Release(Chain3);
                }
            }
        }
        else if (View && Promote("initial", TRUE))
        {
            if (Child) ExitProcess(winetest_get_failures() != 0);
            EnumWindows(ShowTaskbar, FALSE);
            Replacement();
            Events(Width, Height);
            ExitOwner();
            ok(SetPropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD, ULongToHandle(GetTickCount() | 1)), "Cannot hold restore\n");
            ShowWindow(Window, SW_SHOW);
            SetForegroundWindow(Window);
            UpdateWindow(Window);
            Draw(0);
            RemovePropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD);
            Promote("owner restored after child exit", FALSE);
            ModeChange();
            OtherDisplay(Width, Height);
            DestroyWindow(Window);
            Window = NULL;
            DWM_FLIP_STATS Gone = Observe();
            ok(!Gone.Window && Gone.EventRevocations > Active.EventRevocations, "Destroyed owner retained\n");
            EnumWindows(ShowTaskbar, TRUE);
        }
        if (View) ID3D11RenderTargetView_Release(View);
        if (Credit) CloseHandle(Credit);
        IDXGISwapChain_Release(Chain);
        ID3D11DeviceContext_Release(Context);
        ID3D11Device_Release(Device);
    }
    if (Window) DestroyWindow(Window);
    SetCursor(Old);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
