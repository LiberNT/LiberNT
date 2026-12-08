/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Measures what a screen-sized Direct3D swap chain costs per presented frame
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#define WIN32_NO_STATUS
#include <apitest.h>
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>

#include <libernt/dwmprof.h>
#include <libernt/dwmpresenttracenames.h>

#include "idle_cost.h"

#define PRESENT_FRAMES 240

static const WCHAR PresentClass[] = L"DwmStackPresentCost";

typedef HRESULT (WINAPI *PRESENT_START)(ULONG *);
typedef HRESULT (WINAPI *PRESENT_STOP)(ULONG, DPT_SNAPSHOT *, ULONG);
typedef BOOL (WINAPI *PRESENT_CYCLES)(HANDLE, PULONG64);
static PRESENT_START PresentStart;
static PRESENT_STOP PresentStop;
static PRESENT_CYCLES PresentCycles;

static VOID
PresentStages(_In_ PCSTR Name, _In_ ULONG Session, _In_ ULONG Frames)
{
    static DPT_SNAPSHOT Snapshot;
    const DPT_DOMAIN *Domain = &Snapshot.Domain[0];
    ULONG Metric;

    ZeroMemory(&Snapshot, sizeof(Snapshot));
    if (!PresentStop || !Session || FAILED(PresentStop(Session, &Snapshot, sizeof(Snapshot))) ||
        !(Snapshot.Available & 1) || Domain->Frequency == 0)
        return;
    for (Metric = 0; Metric < DPT_METRIC_COUNT; ++Metric)
    {
        const DPT_COUNTER *Counter = &Domain->Counter[Metric];

        if (Counter->Entered != 0)
            trace("%s stage %s: %I64u calls, %I64u us per frame\n", Name, DptMetricName(Metric), Counter->Entered,
                  (Counter->Ticks * 1000000ull) / Domain->Frequency / Frames);
    }
}

static VOID
PresentRun(_In_ HWND Window, _In_ PCSTR Name, _In_ DXGI_FORMAT Format, _In_ BOOL Fullscreen,
           _In_ DXGI_SWAP_EFFECT Effect, _In_ UINT Interval, _In_ LONGLONG Frequency)
{
    DXGI_SWAP_CHAIN_DESC Desc = {0};
    IDXGISwapChain *SwapChain = NULL;
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Texture2D *Buffer = NULL;
    ID3D11RenderTargetView *View = NULL;
    IDLE_SAMPLE Before, After;
    ULONG64 OwnBefore = 0, OwnAfter = 0;
    ULONG Frame, Session = 0, Failed = 0, Other = 0;
    HRESULT FirstOther = S_OK;
    ULONGLONG ElapsedUs;
    RECT Client;
    HRESULT hr;

    GetClientRect(Window, &Client);
    Desc.BufferDesc.Width = Client.right;
    Desc.BufferDesc.Height = Client.bottom;
    Desc.BufferDesc.Format = Format;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = Effect == DXGI_SWAP_EFFECT_DISCARD ? 1 : 2;
    Desc.OutputWindow = Window;
    Desc.Windowed = TRUE;
    Desc.SwapEffect = Effect;
    hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Desc,
                                       &SwapChain, &Device, NULL, &Context);
    ok(hr == S_OK, "%s: D3D11CreateDeviceAndSwapChain returned %#lx\n", Name, hr);
    if (FAILED(hr))
        return;
    if (Fullscreen)
    {
        hr = IDXGISwapChain_SetFullscreenState(SwapChain, TRUE, NULL);
        ok(hr == S_OK, "%s: SetFullscreenState returned %#lx\n", Name, hr);
        if (SUCCEEDED(hr))
        {
            hr = IDXGISwapChain_ResizeBuffers(SwapChain, 0, 0, 0, DXGI_FORMAT_UNKNOWN, 0);
            ok(hr == S_OK, "%s: ResizeBuffers returned %#lx\n", Name, hr);
        }
        GetClientRect(Window, &Client);
    }
    hr = IDXGISwapChain_GetBuffer(SwapChain, 0, &IID_ID3D11Texture2D, (void **)&Buffer);
    ok(hr == S_OK, "%s: GetBuffer returned %#lx\n", Name, hr);
    if (Buffer)
    {
        hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Buffer, NULL, &View);
        ok(hr == S_OK, "%s: CreateRenderTargetView returned %#lx\n", Name, hr);
    }
    if (View)
    {
        static const float First[4] = {0.0f, 0.0f, 0.0f, 1.0f};

        ID3D11DeviceContext_ClearRenderTargetView(Context, View, First);
        IDXGISwapChain_Present(SwapChain, 0, 0);
        DwmFlush();

        if (PresentStart && FAILED(PresentStart(&Session)))
            Session = 0;
        IdleSample(&Before);
        if (PresentCycles)
            PresentCycles(GetCurrentProcess(), &OwnBefore);
        for (Frame = 0; Frame < PRESENT_FRAMES; ++Frame)
        {
            float Color[4] = {(Frame & 63) / 63.0f, 0.25f, 1.0f - (Frame & 31) / 31.0f, 1.0f};

            ID3D11DeviceContext_ClearRenderTargetView(Context, View, Color);
            hr = IDXGISwapChain_Present(SwapChain, Interval, 0);
            if (FAILED(hr))
                ++Failed;
            else if (hr != S_OK && Other++ == 0)
                FirstOther = hr;
        }
        if (PresentCycles)
            PresentCycles(GetCurrentProcess(), &OwnAfter);
        IdleSample(&After);
        ok(Failed == 0, "%s: %lu of %u presents failed\n", Name, Failed, PRESENT_FRAMES);
        ok(Other == 0, "%s: %lu of %u presents returned %#lx first\n", Name, Other, PRESENT_FRAMES, FirstOther);
        ok(After.DwmFound, "%s: dwm.exe exited during the presents\n", Name);
        ElapsedUs = ((After.Qpc - Before.Qpc) * 1000000ull) / (ULONGLONG)Frequency;
        trace("%s %ldx%ld %u frames in %I64u ms, %I64u us per frame; dwm.exe %I64u kcycles per frame, "
              "client %I64u kcycles per frame\n",
              Name, Client.right, Client.bottom, PRESENT_FRAMES, ElapsedUs / 1000, ElapsedUs / PRESENT_FRAMES,
              (After.DwmCycles - Before.DwmCycles) / PRESENT_FRAMES / 1000,
              (OwnAfter - OwnBefore) / PRESENT_FRAMES / 1000);
        PresentStages(Name, Session, PRESENT_FRAMES);
    }
    /* TODO: the cost per presented frame needs a non-timing check */
    /* TODO: a windowed present at a sync interval waiting for its vertical blank needs a non-timing check */
    if (View)
        ID3D11RenderTargetView_Release(View);
    if (Buffer)
        ID3D11Texture2D_Release(Buffer);
    if (Fullscreen)
        IDXGISwapChain_SetFullscreenState(SwapChain, FALSE, NULL);
    ID3D11DeviceContext_Release(Context);
    IDXGISwapChain_Release(SwapChain);
    ID3D11Device_Release(Device);
}

START_TEST(present_cost)
{
    WNDCLASSW Class = {0};
    LARGE_INTEGER Frequency;
    IDLE_SAMPLE Probe;
    HMODULE Profiler;
    HWND Window;
    HRESULT hr;

    QueryPerformanceFrequency(&Frequency);
    PresentCycles = (PRESENT_CYCLES)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "QueryProcessCycleTime");
    Profiler = LoadLibraryW(L"dwmprof.dll");
    if (Profiler)
    {
        PresentStart = (PRESENT_START)GetProcAddress(Profiler, "DwmProfileStartCapture");
        PresentStop = (PRESENT_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture");
    }
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = PresentClass;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Window = CreateWindowExW(0, PresentClass, L"present cost", WS_POPUP | WS_VISIBLE, 0, 0,
                             GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL,
                             Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Window == NULL)
        return;
    UpdateWindow(Window);
    hr = DwmFlush();
    IdleSample(&Probe);
    if (hr == DWM_E_COMPOSITIONDISABLED || !Probe.DwmFound)
    {
        skip("Composition is not running\n");
        DestroyWindow(Window);
        return;
    }

    PresentRun(Window, "rgba", DXGI_FORMAT_R8G8B8A8_UNORM, FALSE, DXGI_SWAP_EFFECT_DISCARD, 0, Frequency.QuadPart);
    PresentRun(Window, "bgra", DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, DXGI_SWAP_EFFECT_DISCARD, 0, Frequency.QuadPart);
    PresentRun(Window, "rgba fullscreen", DXGI_FORMAT_R8G8B8A8_UNORM, TRUE, DXGI_SWAP_EFFECT_DISCARD, 0,
               Frequency.QuadPart);
    PresentRun(Window, "bgra flip", DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, 0,
               Frequency.QuadPart);
    PresentRun(Window, "bgra flip vsync", DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, 1,
               Frequency.QuadPart);

    DestroyWindow(Window);
    UnregisterClassW(PresentClass, Class.hInstance);
    if (Profiler)
        FreeLibrary(Profiler);
}
