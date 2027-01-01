/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify compositor drawing thread priority and multi-window DX damage splitting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <tlhelp32.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dwmapi.h>

#include <libernt/dwmframe.h>
#include "frame_work.h"
#include "../../../../base/system/dwm/settings.h"
#include "../../../../base/system/dwm/windowthread.h"

#define SPLIT_WINDOWS    10
#define SPLIT_SIZE       32
#define SPLIT_COLS       5
#define SPLIT_MARGIN     20
#define SPLIT_MAX_WIDTH  672
#define SPLIT_MAX_HEIGHT 452
#define SPLIT_MIN_GAP    16
#define LOAD_FRAMES      60

static const WCHAR SplitClass[] = L"DwmStackDamageSplit";

typedef struct _SPLIT_WINDOW
{
    HWND Window;
    IDXGISwapChain *SwapChain;
    ID3D11RenderTargetView *View;
} SPLIT_WINDOW;

static ULONG
FindDrawingThread(DWORD Process, DWORD *DrawingThread)
{
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 Entry = {sizeof(Entry)};
    ULONG Count = 0;
    BOOL More;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    for (More = Thread32First(Snapshot, &Entry); More; More = Thread32Next(Snapshot, &Entry))
    {
        PWSTR Name = NULL;
        HANDLE Thread;

        if (Entry.th32OwnerProcessID != Process)
            continue;
        Thread = OpenThread(THREAD_QUERY_INFORMATION, FALSE, Entry.th32ThreadID);
        if (Thread == NULL)
            continue;
        if (SUCCEEDED(GetThreadDescription(Thread, &Name)) && !lstrcmpW(Name, DWM_DRAWING_THREAD_NAME))
        {
            *DrawingThread = Entry.th32ThreadID;
            ++Count;
        }
        LocalFree(Name);
        CloseHandle(Thread);
    }
    CloseHandle(Snapshot);
    return Count;
}

static VOID
TestCompositorPriority(VOID)
{
    HWND Window = FindWindowW(DWM_SETTINGS_CLASS, NULL);
    DWORD Process = 0, ThreadId = 0;
    HANDLE Thread;
    ULONG Found;
    int Priority;

    if (Window == NULL)
    {
        skip("the LiberNT compositor is not running\n");
        return;
    }
    GetWindowThreadProcessId(Window, &Process);
    Found = FindDrawingThread(Process, &ThreadId);
    ok(Found == 1, "found %lu drawing threads\n", Found);
    if (Found != 1)
        return;
    Thread = OpenThread(THREAD_QUERY_INFORMATION, FALSE, ThreadId);
    ok(Thread != NULL, "OpenThread(%lu) failed, error %lu\n", ThreadId, GetLastError());
    if (Thread == NULL)
        return;
    Priority = GetThreadPriority(Thread);
    ok(Priority == THREAD_PRIORITY_ABOVE_NORMAL,
       "drawing thread priority is %d, expected %d\n",
       Priority, THREAD_PRIORITY_ABOVE_NORMAL);
    CloseHandle(Thread);
}

static LRESULT CALLBACK
SplitWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static VOID
PumpMessages(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static volatile LONG g_LoadStop;

static DWORD WINAPI
CpuBurnThread(LPVOID Parameter)
{
    volatile ULONG Accum = (ULONG)(ULONG_PTR)Parameter + 1;

    while (InterlockedCompareExchange(&g_LoadStop, 0, 0) == 0)
    {
        ULONG i;

        for (i = 0; i < 4096; ++i)
            Accum = Accum * 1664525u + 1013904223u;
    }
    return Accum;
}

static VOID
TestMultiDxDamageSplit(VOID)
{
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    PROFILE_START ProfileStart = Profiler ? (PROFILE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    PROFILE_STOP ProfileStop = Profiler ? (PROFILE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    BOOL Enabled = FALSE, Off = TRUE;
    HANDLE OpenTransition = NULL;
    HWND Shield = NULL;
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIFactory *Factory = NULL;
    SPLIT_WINDOW Items[SPLIT_WINDOWS];
    ULONG Index, Frame, Session = 0;
    ULONGLONG WorstPixels = 0;
    ULONGLONG RoundFrames[5] = {0}, RoundPixels[5] = {0};
    ULONG RoundWrong[5] = {0};
    COLORREF RoundSampleGot[5] = {0}, RoundSampleExpected[5] = {0};
    ULONG RoundSampleWindow[5] = {0};
    int ScreenW, ScreenH, OriginX, RowY0, RowY1, StepX, BoundingW, BoundingH;
    int AvailW, AvailH;
    RECT ScreenRect, WorkArea, Area;
    ULONGLONG BoundingArea;
    const ULONGLONG WindowArea = (ULONGLONG)SPLIT_WINDOWS * SPLIT_SIZE * SPLIT_SIZE;
    HRESULT hr;

    ZeroMemory(Items, sizeof(Items));
    if (!ProfileStart || !ProfileStop || FAILED(DwmIsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("The compositor or its profiler is not available\n");
        if (Profiler)
            FreeLibrary(Profiler);
        return;
    }

    ScreenW = GetSystemMetrics(SM_CXSCREEN);
    ScreenH = GetSystemMetrics(SM_CYSCREEN);
    SetRect(&ScreenRect, 0, 0, ScreenW, ScreenH);
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &WorkArea, 0) ||
        !IntersectRect(&Area, &ScreenRect, &WorkArea))
    {
        Area = ScreenRect;
    }
    AvailW = min((int)(Area.right - Area.left) - 2 * SPLIT_MARGIN, SPLIT_MAX_WIDTH);
    AvailH = min((int)(Area.bottom - Area.top) - 2 * SPLIT_MARGIN, SPLIT_MAX_HEIGHT);
    if (ScreenW <= 0 || ScreenH <= 0 ||
        AvailW < SPLIT_COLS * SPLIT_SIZE + (SPLIT_COLS - 1) * SPLIT_MIN_GAP ||
        AvailH < 4 * SPLIT_SIZE)
    {
        skip("Primary display %dx%d is too small for %u disjoint DX windows\n",
             ScreenW, ScreenH, SPLIT_WINDOWS);
        FreeLibrary(Profiler);
        return;
    }

    OriginX = (int)Area.left + SPLIT_MARGIN;
    RowY0 = (int)Area.top + SPLIT_MARGIN;
    StepX = (AvailW - SPLIT_SIZE) / (SPLIT_COLS - 1);
    RowY1 = RowY0 + AvailH - SPLIT_SIZE;
    BoundingW = (SPLIT_COLS - 1) * StepX + SPLIT_SIZE;
    BoundingH = RowY1 - RowY0 + SPLIT_SIZE;
    BoundingArea = (ULONGLONG)BoundingW * (ULONGLONG)BoundingH;
    if (OriginX < 0 || RowY0 < 0 || OriginX + BoundingW > ScreenW || RowY0 + BoundingH > ScreenH ||
        BoundingArea <= WindowArea * 4)
    {
        skip("Primary display %dx%d cannot fit %u disjoint DX windows\n",
             ScreenW, ScreenH, SPLIT_WINDOWS);
        FreeLibrary(Profiler);
        return;
    }

    OpenTransition = RemovePropW(GetDesktopWindow(), DWM_PROP_OPEN_TRANSITION);
    SetCursorPos(ScreenW - 1, ScreenH / 2);

    Shield = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", NULL, WS_POPUP,
                             (int)Area.left, (int)Area.top,
                             min((int)(Area.right - Area.left), BoundingW + 2 * SPLIT_MARGIN),
                             min((int)(Area.bottom - Area.top), BoundingH + 2 * SPLIT_MARGIN),
                             NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Shield != NULL, "CreateWindowExW(Shield) failed, error %lu\n", GetLastError());
    if (!Shield)
        goto Cleanup;
    DwmSetWindowAttribute(Shield, DWMWA_TRANSITIONS_FORCEDISABLED, &Off, sizeof(Off));
    ShowWindow(Shield, SW_SHOWNOACTIVATE);
    UpdateWindow(Shield);

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION,
                           &Device, NULL, &Context);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Cleanup;
    hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&DxgiDevice);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = IDXGIDevice_GetAdapter(DxgiDevice, &Adapter);
    if (SUCCEEDED(hr))
        hr = IDXGIAdapter_GetParent(Adapter, &IID_IDXGIFactory, (void **)&Factory);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Cleanup;

    for (Index = 0; Index < SPLIT_WINDOWS; ++Index)
    {
        DXGI_SWAP_CHAIN_DESC Desc;
        ID3D11Texture2D *Buffer = NULL;
        int X = OriginX + (int)(Index % SPLIT_COLS) * StepX;
        int Y = (Index < SPLIT_COLS) ? RowY0 : RowY1;

        Items[Index].Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                              SplitClass, L"split", WS_POPUP,
                                              X, Y, SPLIT_SIZE, SPLIT_SIZE,
                                              NULL, NULL, GetModuleHandleW(NULL), NULL);
        ok(Items[Index].Window != NULL, "CreateWindowExW(%lu) failed, error %lu\n", Index, GetLastError());
        if (!Items[Index].Window)
            goto Cleanup;
        DwmSetWindowAttribute(Items[Index].Window, DWMWA_TRANSITIONS_FORCEDISABLED, &Off, sizeof(Off));
        ShowWindow(Items[Index].Window, SW_SHOWNOACTIVATE);
        UpdateWindow(Items[Index].Window);

        ZeroMemory(&Desc, sizeof(Desc));
        Desc.BufferDesc.Width = SPLIT_SIZE;
        Desc.BufferDesc.Height = SPLIT_SIZE;
        Desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        Desc.SampleDesc.Count = 1;
        Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        Desc.BufferCount = 2;
        Desc.OutputWindow = Items[Index].Window;
        Desc.Windowed = TRUE;
        Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        hr = IDXGIFactory_CreateSwapChain(Factory, (IUnknown *)Device, &Desc, &Items[Index].SwapChain);
        ok_hr(hr, S_OK);
        if (FAILED(hr))
            goto Cleanup;
        hr = IDXGISwapChain_GetBuffer(Items[Index].SwapChain, 0, &IID_ID3D11Texture2D, (void **)&Buffer);
        ok_hr(hr, S_OK);
        if (FAILED(hr))
            goto Cleanup;
        hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Buffer, NULL, &Items[Index].View);
        ID3D11Texture2D_Release(Buffer);
        ok_hr(hr, S_OK);
        if (FAILED(hr))
            goto Cleanup;
    }

    for (Frame = 0; Frame < 2; ++Frame)
    {
        const FLOAT Warm[4] = {0.1f * (Frame + 1), 0.2f, 0.3f, 1.0f};

        for (Index = 0; Index < SPLIT_WINDOWS; ++Index)
        {
            ID3D11DeviceContext_ClearRenderTargetView(Context, Items[Index].View, Warm);
            ok_hr(IDXGISwapChain_Present(Items[Index].SwapChain, 0, 0), S_OK);
        }
        PumpMessages();
        ok_hr(DwmFlush(), S_OK);
    }

    for (Frame = 0; Frame < ARRAYSIZE(RoundFrames); ++Frame)
    {
        static DPT_SNAPSHOT Snapshot;
        ULONGLONG RedrawnPixels, BeginCalls;
        HDC Screen;

        ok_hr(DwmFlush(), S_OK);
        ok_hr(ProfileStart(&Session), S_OK);
        for (Index = 0; Index < SPLIT_WINDOWS; ++Index)
        {
            BYTE Red = (BYTE)(32 + Frame * 40 + Index * 4);
            BYTE Green = (BYTE)(80 + Frame * 24);
            BYTE Blue = (BYTE)(220 - Frame * 32 - Index * 4);
            const FLOAT Color[4] = {Red / 255.0f, Green / 255.0f, Blue / 255.0f, 1.0f};

            ID3D11DeviceContext_ClearRenderTargetView(Context, Items[Index].View, Color);
            ok_hr(IDXGISwapChain_Present(Items[Index].SwapChain, 0, 0), S_OK);
        }
        ok_hr(DwmFlush(), S_OK);
        ZeroMemory(&Snapshot, sizeof(Snapshot));
        ok_hr(ProfileStop(Session, &Snapshot, sizeof(Snapshot)), S_OK);
        Session = 0;

        BeginCalls = Snapshot.Domain[0].Counter[DPT_BEGIN].Entered;
        RedrawnPixels = Snapshot.Domain[0].Counter[DPT_BEGIN].Bytes / sizeof(ULONG);
        RoundFrames[Frame] = BeginCalls;
        RoundPixels[Frame] = RedrawnPixels;
        if (RedrawnPixels > WorstPixels)
            WorstPixels = RedrawnPixels;

        Screen = GetDC(NULL);
        if (Screen != NULL)
        {
            for (Index = 0; Index < SPLIT_WINDOWS; ++Index)
            {
                int X = OriginX + (int)(Index % SPLIT_COLS) * StepX + SPLIT_SIZE / 2;
                int Y = ((Index < SPLIT_COLS) ? RowY0 : RowY1) + SPLIT_SIZE / 2;
                COLORREF Expected = RGB(32 + Frame * 40 + Index * 4,
                                        80 + Frame * 24,
                                        220 - Frame * 32 - Index * 4);
                COLORREF Got = GetPixel(Screen, X, Y);

                if (Got != Expected)
                {
                    if (RoundWrong[Frame]++ == 0)
                    {
                        RoundSampleWindow[Frame] = Index;
                        RoundSampleGot[Frame] = Got;
                        RoundSampleExpected[Frame] = Expected;
                    }
                }
            }
            ReleaseDC(NULL, Screen);
        }
        else
        {
            RoundWrong[Frame] = SPLIT_WINDOWS;
        }
    }

    for (Frame = 0; Frame < ARRAYSIZE(RoundFrames); ++Frame)
    {
        trace("split round %lu: frames=%I64u redrawn=%I64u px wrong=%lu (windows=%I64u px, bbox=%I64u px)\n",
              Frame, RoundFrames[Frame], RoundPixels[Frame], RoundWrong[Frame], WindowArea, BoundingArea);
        ok(RoundFrames[Frame] >= 1,
           "split round %lu composed no frames\n", Frame);
        ok(RoundWrong[Frame] == 0,
           "split round %lu missed %lu/%u windows (first window %lu shows 0x%06lx instead of 0x%06lx)\n",
           Frame, RoundWrong[Frame], SPLIT_WINDOWS, RoundSampleWindow[Frame],
           (ULONG)RoundSampleGot[Frame], (ULONG)RoundSampleExpected[Frame]);
    }

    ok(WorstPixels < BoundingArea / 2,
       "10 disjoint DX windows redrew up to %I64u px across %u rounds (windows=%I64u px, bbox=%I64u px)\n",
       WorstPixels, (UINT)ARRAYSIZE(RoundFrames), WindowArea, BoundingArea);

    {
        SYSTEM_INFO SysInfo;
        HANDLE Workers[16];
        ULONG WorkerCount, i;
        LARGE_INTEGER Freq, T0, T1;
        ULONGLONG MinUs = ~0ull, MaxUs = 0, SumUs = 0;
        static DPT_SNAPSHOT LoadSnapshot;

        GetSystemInfo(&SysInfo);
        WorkerCount = SysInfo.dwNumberOfProcessors;
        if (WorkerCount < 2)
            WorkerCount = 2;
        if (WorkerCount > ARRAYSIZE(Workers))
            WorkerCount = ARRAYSIZE(Workers);

        QueryPerformanceFrequency(&Freq);
        InterlockedExchange(&g_LoadStop, 0);
        for (i = 0; i < WorkerCount; ++i)
            Workers[i] = CreateThread(NULL, 0, CpuBurnThread, (LPVOID)(ULONG_PTR)i, 0, NULL);

        ok_hr(DwmFlush(), S_OK);
        ok_hr(ProfileStart(&Session), S_OK);
        for (Frame = 0; Frame < LOAD_FRAMES; ++Frame)
        {
            const FLOAT Color[4] = {(Frame & 31) / 31.0f, 0.3f, 0.7f, 1.0f};
            ULONGLONG DeltaUs;

            QueryPerformanceCounter(&T0);
            for (Index = 0; Index < SPLIT_WINDOWS; ++Index)
            {
                ID3D11DeviceContext_ClearRenderTargetView(Context, Items[Index].View, Color);
                IDXGISwapChain_Present(Items[Index].SwapChain, 0, 0);
            }
            DwmFlush();
            QueryPerformanceCounter(&T1);
            DeltaUs = (ULONGLONG)(T1.QuadPart - T0.QuadPart) * 1000000ull / (ULONGLONG)Freq.QuadPart;
            SumUs += DeltaUs;
            if (DeltaUs < MinUs)
                MinUs = DeltaUs;
            if (DeltaUs > MaxUs)
                MaxUs = DeltaUs;
        }
        ZeroMemory(&LoadSnapshot, sizeof(LoadSnapshot));
        ok_hr(ProfileStop(Session, &LoadSnapshot, sizeof(LoadSnapshot)), S_OK);
        Session = 0;

        InterlockedExchange(&g_LoadStop, 1);
        for (i = 0; i < WorkerCount; ++i)
        {
            if (Workers[i])
            {
                WaitForSingleObject(Workers[i], 5000);
                CloseHandle(Workers[i]);
            }
        }

        {
            const DPT_DOMAIN *Domain = &LoadSnapshot.Domain[0];
            ULONGLONG ComposedFrames = Domain->Counter[DPT_BEGIN].Entered;
            ULONGLONG AvgRedrawn = ComposedFrames ? (Domain->Counter[DPT_BEGIN].Bytes / sizeof(ULONG)) / ComposedFrames : 0;
            ULONGLONG AvgDwmFrameUs = (ComposedFrames && Domain->Frequency) ?
                (Domain->Counter[DPT_FRAME].Ticks * 1000000ull) / Domain->Frequency / ComposedFrames : 0;

            trace("load (%lu threads, %u rounds): client avg %I64u us (min %I64u, max %I64u); "
                  "dwm frames=%I64u avg=%I64u us redrawn=%I64u px/frame\n",
                  WorkerCount, LOAD_FRAMES, SumUs / LOAD_FRAMES, MinUs, MaxUs,
                  ComposedFrames, AvgDwmFrameUs, AvgRedrawn);
        }
    }

Cleanup:
    if (Session)
    {
        static DPT_SNAPSHOT Unused;
        ProfileStop(Session, &Unused, sizeof(Unused));
    }
    for (Index = 0; Index < SPLIT_WINDOWS; ++Index)
    {
        if (Items[Index].View)
            ID3D11RenderTargetView_Release(Items[Index].View);
        if (Items[Index].SwapChain)
            IDXGISwapChain_Release(Items[Index].SwapChain);
        if (Items[Index].Window)
            DestroyWindow(Items[Index].Window);
    }
    if (Factory)
        IDXGIFactory_Release(Factory);
    if (Adapter)
        IDXGIAdapter_Release(Adapter);
    if (DxgiDevice)
        IDXGIDevice_Release(DxgiDevice);
    if (Context)
        ID3D11DeviceContext_Release(Context);
    if (Device)
        ID3D11Device_Release(Device);
    if (Shield)
        DestroyWindow(Shield);
    if (OpenTransition)
        SetPropW(GetDesktopWindow(), DWM_PROP_OPEN_TRANSITION, OpenTransition);
    if (Profiler)
        FreeLibrary(Profiler);
}

START_TEST(damage_split)
{
    WNDCLASSW Class;

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = SplitWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = SplitClass;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    TestCompositorPriority();
    TestMultiDxDamageSplit();
}
