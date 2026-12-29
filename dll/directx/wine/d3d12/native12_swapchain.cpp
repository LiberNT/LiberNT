/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DXGI flip swap chain presented through desktop composition
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#define INITGUID
#include "native12.h"
#include "../d3d11/nativeadapter.h"
#include "native12_device.h"
#include "native12_objects.h"
#include <d3d11.h>
#include <dwmframe.h>
#include <libernt/dwmflip.h>
#include <libernt/dxgi_dcomp.h>
#include <libernt/dxgi_frames.h>
#include "../dxgi/swapchain_rules.h"
#include "../dxgi/flip_display.h"
#include <math.h>

WINE_DEFAULT_DEBUG_CHANNEL(d3d12);

extern "C" DWORD_PTR NTAPI NtUserCallOneParam(DWORD_PTR, DWORD);

#define NATIVE12_MAX_CHAIN_LATENCY 40
#define NATIVE12_SWAPCHAIN_BUFFERS 16
#define NATIVE12_SWAPCHAIN_TEARING 4
#define NATIVE12_SWAPCHAIN_COMPOSED_TEARING 3
#define NATIVE12_SWAPCHAIN_SURFACES (NATIVE12_SWAPCHAIN_BUFFERS + NATIVE12_SWAPCHAIN_TEARING)
#define NATIVE12_SWAPCHAIN_WAIT 5000
#define NATIVE12_SWAPCHAIN_RECORDS 16
#define NATIVE12_SWAPCHAIN_QUEUED_FRAMES 3
#define NATIVE12_SWAPCHAIN_FRAME_WAIT 2000

struct Native12PresentRecord
{
    UINT interval, count;
    D3DKMT_HANDLE context;
    bool independent;
    UINT buffer;
    bool foreign;
    bool composition;
    UINT64 copy_value;
    UINT64 release_value;
    UINT source_width, source_height;
    DWM_DX_SURFACE_EXCHANGE exchange;
    DWM_DCOMP_EXCHANGE dcomp_exchange;
};

struct Native12ReleaseWait
{
    ID3D12Fence *fence;
    UINT64 value;
    HANDLE wait;
    PTP_WAIT readers[2];
    volatile LONG remaining;
};

static VOID CALLBACK Native12ReleaseCallback(PVOID context, BOOLEAN)
{
    Native12ReleaseWait *wait = static_cast<Native12ReleaseWait *>(context);
    wait->fence->Signal(wait->value);
}

static VOID CALLBACK Native12ReaderDone(PTP_CALLBACK_INSTANCE, PVOID context, PTP_WAIT, TP_WAIT_RESULT)
{
    Native12ReleaseWait *wait = static_cast<Native12ReleaseWait *>(context);
    LONG remaining = InterlockedDecrement(&wait->remaining);
    assert(remaining == 0 || remaining == 1);
    if (!remaining) wait->fence->Signal(wait->value);
}

typedef void (WINAPI *PFN_SET_OUTPUT_OWNED)(IDXGIOutput *, BOOL);

static void Native12SetOutputOwned(IDXGIOutput *output, BOOL owned)
{
    HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");
    PFN_SET_OUTPUT_OWNED set = dxgi ? reinterpret_cast<PFN_SET_OUTPUT_OWNED>(GetProcAddress(dxgi, "RosDxgiSetOutputOwned")) : NULL;
    if (set) set(output, owned);
}

static LONG Native12FullscreenStyle(LONG style)
{
    return style & ~(WS_POPUP | WS_MAXIMIZEBOX | WS_MINIMIZEBOX | WS_THICKFRAME | WS_SYSMENU | WS_DLGFRAME | WS_BORDER);
}

static LONG Native12FullscreenExStyle(LONG exstyle)
{
    return exstyle & ~(WS_EX_DLGMODALFRAME | WS_EX_TOOLWINDOW | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_CONTEXTHELP);
}

struct Native12WindowState : public Native12Allocation
{
    HWND window;
    HWND after;
    LONG style, exstyle;
    int x, y, width, height;
    UINT flags;
    bool set_style;
    bool foreground;
};

static DWORD WINAPI Native12ApplyWindowState(void *context)
{
    Native12WindowState *state = static_cast<Native12WindowState *>(context);
    if (state->set_style)
    {
        SetWindowLongW(state->window, GWL_STYLE, state->style);
        SetWindowLongW(state->window, GWL_EXSTYLE, state->exstyle);
    }
    SetWindowPos(state->window, state->after, state->x, state->y, state->width, state->height, state->flags);
    if (state->foreground) SetForegroundWindow(state->window);
    delete state;
    return 0;
}

static void Native12SetWindowState(Native12WindowState *state)
{
    if (GetWindowThreadProcessId(state->window, NULL) == GetCurrentThreadId())
    {
        Native12ApplyWindowState(state);
        return;
    }
    HANDLE thread = CreateThread(NULL, 0, Native12ApplyWindowState, state, 0, NULL);
    if (thread) CloseHandle(thread);
    else delete state;
}

class Native12SwapChain;

struct Native12AltEnterHook : public Native12Allocation
{
    Native12AltEnterHook *next;
    DWORD thread;
    HHOOK hook;
    UINT users;
};

static SRWLOCK native12_alt_enter_lock = SRWLOCK_INIT;
static Native12SwapChain *native12_alt_enter_chains;
static Native12AltEnterHook *native12_alt_enter_hooks;
static LRESULT CALLBACK Native12AltEnterProc(int code, WPARAM wparam, LPARAM lparam);

class Native12SwapChain final : public IDXGISwapChain4, public Native12Allocation
{
public:
    LONG references = 1;
    Native12Device *device;
    Native12CommandQueue *queue;
    IDXGIFactory *factory;
    HWND window;
    bool composition = false;
    ULONGLONG dcomp_surface_token = 0;
    bool dcomp_published = false;
    DXGI_SWAP_CHAIN_DESC1 desc = {};
    DXGI_MODE_ROTATION rotation = DXGI_MODE_ROTATION_IDENTITY;
    DXGI_COLOR_SPACE_TYPE color_space = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    UINT source_width = 0, source_height = 0;
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC fullscreen_desc = {};
    DXGI_RGBA background = {0.0f, 0.0f, 0.0f, 1.0f};
    Native12PrivateData private_data;
    Native12Resource *buffers[NATIVE12_SWAPCHAIN_SURFACES] = {};
    HANDLE shares[NATIVE12_SWAPCHAIN_SURFACES] = {};
    HANDLE release_events[NATIVE12_SWAPCHAIN_SURFACES] = {};
    RXGK_PRIMARY_SET primaries = {};
    HANDLE scanout_done[NATIVE12_SWAPCHAIN_SURFACES] = {};
    DWM_DX_SURFACE_EXCHANGE publication = {};
    HANDLE completion = NULL;
    HANDLE latency = NULL;
    UINT latency_max = 1;
    IDXGIOutput *fullscreen_output = NULL;
    LONG in_set_fullscreen_state = 0;
    LONG windowed_style = 0;
    LONG windowed_exstyle = 0;
    RECT windowed_rect = {};
    bool fullscreen_layout = false;
    bool fullscreen_focused = false;
    Native12SwapChain *alt_enter_next = NULL;
    DWORD alt_enter_thread = 0;
    bool alt_enter_registered = false;
    void RegisterAltEnter();
    void UnregisterAltEnter();
    void ToggleFullscreen();
    bool TryAddRef()
    {
        for (LONG count = references; count > 0; count = references)
            if (InterlockedCompareExchange(&references, count + 1, count) == count) return true;
        return false;
    }
    bool FocusLost()
    {
        if (fullscreen_desc.Windowed || !IsWindow(window)) return false;
        HWND foreground = GetForegroundWindow();
        if (foreground == window) fullscreen_focused = true;
        return fullscreen_focused && foreground && foreground != window && IsWindowVisible(foreground);
    }
    WCHAR fullscreen_device[32] = {};
    bool fullscreen_mode = false;
    bool foreign = false;
    bool foreign_known = false;
    D3DKMT_HANDLE foreign_share = 0;
    D3DKMT_HANDLE foreign_resource = 0;
    D3DKMT_HANDLE foreign_allocation = 0;
    UINT foreign_width = 0;
    UINT foreign_height = 0;
    UINT foreign_pitch = 0;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT readback_layout = {};
    UINT64 readback_size = 0;
    ID3D12Fence *copy_fence = NULL;
    UINT64 copy_value = 0;
    Native12PresentRecord records[NATIVE12_SWAPCHAIN_RECORDS] = {};
    HANDLE record_events[NATIVE12_SWAPCHAIN_RECORDS] = {};
    ID3D12Resource *record_readback[NATIVE12_SWAPCHAIN_RECORDS] = {};
    ID3D12CommandAllocator *record_allocator[NATIVE12_SWAPCHAIN_RECORDS] = {};
    ID3D12GraphicsCommandList *record_list[NATIVE12_SWAPCHAIN_RECORDS] = {};
    void *record_data[NATIVE12_SWAPCHAIN_RECORDS] = {};
    UINT record_order[NATIVE12_SWAPCHAIN_RECORDS] = {};
    bool record_busy[NATIVE12_SWAPCHAIN_RECORDS] = {};
    UINT record_head = 0, record_count = 0;
    LONG frames_completed = 0, frames_dropped = 0;
    /* Queued frames publish after Present returned, so the first one makes sure that the window has a surface */
    LONG surface_reserved = 0;
    SRWLOCK record_lock = SRWLOCK_INIT;
    HANDLE worker = NULL, worker_wake = NULL, worker_space = NULL, worker_idle = NULL, worker_stop = NULL;
    HANDLE worker_copy = NULL;
    Native12PresentRecord newest = {};
    bool newest_waiting = false;
    HANDLE display = NULL, display_wake = NULL, display_idle = NULL, display_stop = NULL;
    ID3D12Fence *release_fences[NATIVE12_SWAPCHAIN_SURFACES] = {};
    UINT64 release_values[NATIVE12_SWAPCHAIN_SURFACES] = {};
    Native12ReleaseWait release_waits[NATIVE12_SWAPCHAIN_SURFACES] = {};
    HANDLE tearing_release = NULL;
    UINT64 tearing_armed[NATIVE12_SWAPCHAIN_TEARING] = {};
    UINT tearing_next = 0, tearing_count = 0;
    SRWLOCK lock = SRWLOCK_INIT;
    UINT current = 0;
    UINT present_count = 0;
    DxgiFrameStatistics statistics;
    bool first_frame = true;

    Native12SwapChain(Native12CommandQueue *owner, IDXGIFactory *parent, HWND target)
        : device(owner->device), queue(owner), factory(parent), window(target)
    {
        queue->AddRef();
        factory->AddRef();
    }
    ~Native12SwapChain()
    {
        UnregisterAltEnter();
        StopWorker();
        if (!fullscreen_desc.Windowed) SetFullscreenState(FALSE, NULL);
        if (fullscreen_output)
        {
            Native12SetOutputOwned(fullscreen_output, FALSE);
            fullscreen_output->Release();
        }
        RetirePublication();
        DestroyDCompSurface();
        WaitForQueue();
        ReleaseForeign();
        ReleaseBuffers();
        for (UINT i = 0; i < NATIVE12_SWAPCHAIN_SURFACES; ++i)
            if (release_fences[i]) release_fences[i]->Release();
        HANDLE handles[] = {worker_wake, worker_space, worker_idle, worker_stop, worker_copy,
                display_wake, display_idle, display_stop};
        for (UINT i = 0; i < ARRAYSIZE(handles); ++i)
            if (handles[i]) CloseHandle(handles[i]);
        if (completion) CloseHandle(completion);
        if (latency) CloseHandle(latency);
        if (tearing_release) CloseHandle(tearing_release);
        factory->Release();
        queue->Release();
    }

    HRESULT AllocateBuffers(const DXGI_SWAP_CHAIN_DESC1 &requested, bool windowed);
    void ReleaseBuffers();
    HRESULT ChangeMode(IDXGIOutput *output, const DXGI_MODE_DESC &requested);
    void RestoreMode();
    HRESULT SetupFullscreenWindow(int x, int y, int width, int height);
    void RestoreWindow(const RECT *rect);
    bool ForeignAdapter();
    HRESULT OpenForeignSurface(D3DKMT_HANDLE share);
    void CloseForeignSurface();
    HRESULT RecordReadBack(UINT slot, UINT buffer);
    HRESULT OpenRecordList(UINT slot);
    HRESULT PresentToDriver(UINT slot, UINT buffer, ID3D12Resource *source);
    bool TryTakeTearingSurface(UINT slot, UINT *surface);
    HRESULT AcquireTearingSurface(UINT flags, UINT *surface);
    HRESULT ConvertReadBack(ID3D12Resource *readback, UINT width_limit, UINT height_limit, BYTE *target, UINT target_pitch,
            UINT target_width, UINT target_height);
    HRESULT WriteForeign(RECT *rect, ID3D12Resource *readback, UINT width_limit, UINT height_limit);
    HRESULT WriteWindow(ID3D12Resource *readback, UINT width_limit, UINT height_limit);
    HRESULT PrepareExchange(UINT slot, UINT buffer);
    HRESULT ReserveSurface();
    void ReturnReservation();
    HRESULT StartWorker();
    void StopWorker();
    HRESULT AcquireRecord(UINT flags, UINT *slot);
    void QueueRecord(UINT slot);
    void FreeRecord(UINT slot);
    void ShowNewest(const Native12PresentRecord &record);
    void PublishRecord(const Native12PresentRecord &record, bool completed);
    void CompleteRecord(UINT slot);
    void ArmRelease(UINT buffer, UINT64 value, bool published);
    void WorkerLoop();
    void DisplayLoop();
    static DWORD WINAPI WorkerMain(void *context)
    {
        static_cast<Native12SwapChain *>(context)->WorkerLoop();
        return 0;
    }
    static DWORD WINAPI DisplayMain(void *context)
    {
        static_cast<Native12SwapChain *>(context)->DisplayLoop();
        return 0;
    }
    HRESULT PublishForeign(UINT slot);
    void ReleaseForeign();
    HRESULT RetirePublication();
    HRESULT SignalQueueFence();
    HRESULT SetEventAfterQueue(HANDLE event);
    HRESULT WaitForQueue();

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (!out) return E_POINTER;
        if (IsEqualGUID(iid, IID_IDXGISwapChain4) || IsEqualGUID(iid, IID_IDXGISwapChain3)
                || IsEqualGUID(iid, IID_IDXGISwapChain2) || IsEqualGUID(iid, IID_IDXGISwapChain1)
                || IsEqualGUID(iid, IID_IDXGISwapChain) || IsEqualGUID(iid, IID_IDXGIDeviceSubObject)
                || IsEqualGUID(iid, IID_IDXGIObject) || IsEqualGUID(iid, IID_IUnknown))
        {
            *out = static_cast<IDXGISwapChain4 *>(this);
            AddRef();
            return S_OK;
        }
        *out = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&references); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        ULONG count = InterlockedDecrement(&references);
        if (!count) delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID guid, UINT size, const void *data) override
    {
        return private_data.Set(guid, size, data, NULL);
    }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID guid, const IUnknown *data) override
    {
        return private_data.SetInterface(guid, const_cast<IUnknown *>(data));
    }
    HRESULT EnsureDCompSurface()
    {
        if (dcomp_surface_token) return S_OK;
        DWM_DCOMP_EXCHANGE req = {};
        req.StructSize = sizeof(req);
        req.Op = DWM_DCOMP_OP_SURFACE_CREATE;
        NTSTATUS status = static_cast<NTSTATUS>(NtUserCallOneParam(reinterpret_cast<DWORD_PTR>(&req), DWM_ROUTINE_DCOMP));
        if (status < 0) return Native12StatusToHresult(status);
        dcomp_surface_token = req.SurfaceToken;
        return S_OK;
    }
    void DestroyDCompSurface()
    {
        if (!dcomp_surface_token) return;
        DWM_DCOMP_EXCHANGE req = {};
        req.StructSize = sizeof(req);
        req.Op = DWM_DCOMP_OP_SURFACE_DESTROY;
        req.SurfaceToken = dcomp_surface_token;
        NtUserCallOneParam(reinterpret_cast<DWORD_PTR>(&req), DWM_ROUTINE_DCOMP);
        dcomp_surface_token = 0;
        dcomp_published = false;
    }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID guid, UINT *size, void *data) override
    {
        if (IsEqualGUID(guid, GUID_LiberNTSwapChainFrames))
        {
            if (!size) return E_INVALIDARG;
            if (*size < sizeof(LIBERNT_SWAPCHAIN_FRAMES) || !data)
            {
                *size = sizeof(LIBERNT_SWAPCHAIN_FRAMES);
                return data ? DXGI_ERROR_MORE_DATA : S_OK;
            }
            LIBERNT_SWAPCHAIN_FRAMES frames;
            frames.Completed = static_cast<ULONG>(InterlockedCompareExchange(&frames_completed, 0, 0));
            frames.Dropped = static_cast<ULONG>(InterlockedCompareExchange(&frames_dropped, 0, 0));
            memcpy(data, &frames, sizeof(frames));
            *size = sizeof(frames);
            return S_OK;
        }
        if (IsEqualGUID(guid, GUID_LiberNTDCompSurfaceToken))
        {
            if (!composition) return DXGI_ERROR_NOT_FOUND;
            if (!size) return E_INVALIDARG;
            if (*size < sizeof(LIBERNT_DCOMP_SURFACE_TOKEN) || !data)
            {
                *size = sizeof(LIBERNT_DCOMP_SURFACE_TOKEN);
                return data ? DXGI_ERROR_MORE_DATA : S_OK;
            }
            AcquireSRWLockExclusive(&lock);
            HRESULT hr = EnsureDCompSurface();
            ULONGLONG tok = dcomp_surface_token;
            ReleaseSRWLockExclusive(&lock);
            if (FAILED(hr)) return hr;
            LIBERNT_DCOMP_SURFACE_TOKEN out_tok = {tok};
            memcpy(data, &out_tok, sizeof(out_tok));
            *size = sizeof(out_tok);
            return S_OK;
        }
        return private_data.Get(guid, size, data);
    }
    HRESULT STDMETHODCALLTYPE GetParent(REFIID iid, void **out) override { return factory->QueryInterface(iid, out); }
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID iid, void **out) override { return out ? queue->QueryInterface(iid, out) : E_POINTER; }
    HRESULT STDMETHODCALLTYPE Present(UINT interval, UINT flags) override { return Present1(interval, flags, NULL); }
    HRESULT STDMETHODCALLTYPE GetBuffer(UINT index, REFIID iid, void **out) override
    {
        if (!out) return DXGI_ERROR_INVALID_CALL;
        *out = NULL;
        if (index >= desc.BufferCount || !buffers[index]) return DXGI_ERROR_INVALID_CALL;
        return buffers[index]->QueryInterface(iid, out);
    }
    HRESULT STDMETHODCALLTYPE SetFullscreenState(BOOL fullscreen, IDXGIOutput *output) override
    {
        if (composition || (!fullscreen && output)) return DXGI_ERROR_INVALID_CALL;
        if (fullscreen && (static_cast<UINT>(fullscreen_desc.ScanlineOrdering) > DXGI_MODE_SCANLINE_ORDER_LOWER_FIELD_FIRST
                || static_cast<UINT>(fullscreen_desc.Scaling) > DXGI_MODE_SCALING_STRETCHED)) return DXGI_ERROR_INVALID_CALL;
        HRESULT hr = S_OK;
        if (output) output->AddRef();
        else if (FAILED(hr = GetContainingOutput(&output))) return !fullscreen && fullscreen_desc.Windowed ? S_OK : hr;
        if (InterlockedExchange(&in_set_fullscreen_state, 1))
        {
            output->Release();
            return !fullscreen_desc.Windowed == !!fullscreen ? S_OK : DXGI_STATUS_MODE_CHANGE_IN_PROGRESS;
        }
        if (FAILED(hr = ApplyFullscreen(fullscreen, output)))
        {
            output->Release();
            hr = DXGI_ERROR_NOT_CURRENTLY_AVAILABLE;
        }
        else
        {
            if (!fullscreen)
            {
                output->Release();
                output = NULL;
            }
            if (fullscreen_output)
            {
                Native12SetOutputOwned(fullscreen_output, FALSE);
                fullscreen_output->Release();
            }
            fullscreen_output = output;
            if (fullscreen_output) Native12SetOutputOwned(fullscreen_output, TRUE);
        }
        InterlockedExchange(&in_set_fullscreen_state, 0);
        return hr;
    }
    HRESULT ApplyFullscreen(BOOL fullscreen, IDXGIOutput *output)
    {
        DXGI_OUTPUT_DESC output_desc;
        HRESULT hr;
        if (desc.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH)
        {
            if (fullscreen)
            {
                DXGI_MODE_DESC mode = {};
                mode.Width = desc.Width;
                mode.Height = desc.Height;
                mode.RefreshRate = fullscreen_desc.RefreshRate;
                mode.Format = desc.Format;
                if (FAILED(hr = ChangeMode(output, mode))) return hr;
            }
            else RestoreMode();
        }
        if (fullscreen)
        {
            if (FAILED(hr = output->GetDesc(&output_desc))) return hr;
            const RECT &area = output_desc.DesktopCoordinates;
            if (fullscreen_desc.Windowed)
            {
                if (FAILED(hr = SetupFullscreenWindow(area.left, area.top, area.right - area.left, area.bottom - area.top)))
                    return hr;
                fullscreen_focused = GetForegroundWindow() == window;
            }
            else
            {
                MoveWindow(window, area.left, area.top, area.right - area.left, area.bottom - area.top, TRUE);
                ShowWindow(window, SW_SHOW);
            }
        }
        else if (!fullscreen_desc.Windowed) RestoreWindow(&windowed_rect);
        fullscreen_desc.Windowed = !fullscreen;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFullscreenState(BOOL *fullscreen, IDXGIOutput **output) override
    {
        if (composition) return DXGI_ERROR_INVALID_CALL;
        if (fullscreen) *fullscreen = !fullscreen_desc.Windowed;
        if (output)
        {
            *output = NULL;
            if (!fullscreen_desc.Windowed)
            {
                if (!fullscreen_output)
                {
                    HRESULT hr = GetContainingOutput(&fullscreen_output);
                    if (FAILED(hr)) return hr;
                }
                fullscreen_output->AddRef();
                *output = fullscreen_output;
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDesc(DXGI_SWAP_CHAIN_DESC *out) override
    {
        if (!out) return E_INVALIDARG;
        ZeroMemory(out, sizeof(*out));
        out->BufferDesc.Width = desc.Width;
        out->BufferDesc.Height = desc.Height;
        out->BufferDesc.RefreshRate = fullscreen_desc.RefreshRate;
        out->BufferDesc.Format = desc.Format;
        out->BufferDesc.ScanlineOrdering = fullscreen_desc.ScanlineOrdering;
        out->BufferDesc.Scaling = fullscreen_desc.Scaling;
        out->SampleDesc = desc.SampleDesc;
        out->BufferUsage = desc.BufferUsage;
        out->BufferCount = desc.BufferCount;
        out->OutputWindow = window;
        out->Windowed = fullscreen_desc.Windowed;
        out->SwapEffect = desc.SwapEffect;
        out->Flags = desc.Flags;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ResizeBuffers(UINT count, UINT width, UINT height, DXGI_FORMAT format,
            UINT flags) override;
    HRESULT STDMETHODCALLTYPE ResizeTarget(const DXGI_MODE_DESC *mode) override
    {
        if (!mode || composition) return DXGI_ERROR_INVALID_CALL;
        RECT current = {};
        GetWindowRect(window, &current);
        if (fullscreen_desc.Windowed)
        {
            RECT rect = {0, 0, static_cast<LONG>(mode->Width), static_cast<LONG>(mode->Height)};
            AdjustWindowRectEx(&rect, GetWindowLongW(window, GWL_STYLE), FALSE, GetWindowLongW(window, GWL_EXSTYLE));
            MoveWindow(window, current.left, current.top, rect.right - rect.left, rect.bottom - rect.top, TRUE);
            return S_OK;
        }
        IDXGIOutput *output = NULL;
        DXGI_OUTPUT_DESC output_desc;
        HRESULT hr = GetContainingOutput(&output);
        if (SUCCEEDED(hr)) hr = output->GetDesc(&output_desc);
        bool moved = SUCCEEDED(hr) && (output_desc.DesktopCoordinates.right - output_desc.DesktopCoordinates.left != current.right - current.left
                || output_desc.DesktopCoordinates.bottom - output_desc.DesktopCoordinates.top != current.bottom - current.top);
        if (moved) windowed_rect = current;
        if (SUCCEEDED(hr) && (desc.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH))
        {
            hr = ChangeMode(output, *mode);
            if (SUCCEEDED(hr)) hr = output->GetDesc(&output_desc);
        }
        if (output) output->Release();
        if (FAILED(hr)) return hr;
        const RECT &area = output_desc.DesktopCoordinates;
        if (moved) return SetupFullscreenWindow(area.left, area.top, area.right - area.left, area.bottom - area.top);
        MoveWindow(window, area.left, area.top, area.right - area.left, area.bottom - area.top, TRUE);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetContainingOutput(IDXGIOutput **out) override
    {
        if (!out) return DXGI_ERROR_INVALID_CALL;
        *out = NULL;
        if (composition) return DXGI_ERROR_INVALID_CALL;
        if (fullscreen_output)
        {
            fullscreen_output->AddRef();
            *out = fullscreen_output;
            return S_OK;
        }
        HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
        for (UINT index = 0;; ++index)
        {
            IDXGIOutput *candidate = NULL;
            HRESULT hr = device->adapter->EnumOutputs(index, &candidate);
            if (FAILED(hr)) return NativeOutputError(device->km_adapter, index, hr);
            DXGI_OUTPUT_DESC output_desc;
            hr = candidate->GetDesc(&output_desc);
            if (SUCCEEDED(hr) && output_desc.Monitor == monitor)
            {
                *out = candidate;
                return S_OK;
            }
            candidate->Release();
        }
    }
    HRESULT STDMETHODCALLTYPE GetFrameStatistics(DXGI_FRAME_STATISTICS *out) override
    {
        if (!out) return DXGI_ERROR_INVALID_CALL;
        AcquireSRWLockExclusive(&lock);
        HRESULT hr = statistics.Query(window, true, out);
        ReleaseSRWLockExclusive(&lock);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE GetLastPresentCount(UINT *out) override
    {
        if (!out) return DXGI_ERROR_INVALID_CALL;
        *out = present_count;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDesc1(DXGI_SWAP_CHAIN_DESC1 *out) override
    {
        if (!out) return E_INVALIDARG;
        *out = desc;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFullscreenDesc(DXGI_SWAP_CHAIN_FULLSCREEN_DESC *out) override
    {
        if (!out) return E_INVALIDARG;
        if (composition) return DXGI_ERROR_INVALID_CALL;
        *out = fullscreen_desc;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetHwnd(HWND *out) override
    {
        if (!out) return DXGI_ERROR_INVALID_CALL;
        *out = composition ? NULL : window;
        return composition ? DXGI_ERROR_INVALID_CALL : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCoreWindow(REFIID, void **out) override
    {
        if (out) *out = NULL;
        return DXGI_ERROR_INVALID_CALL;
    }
    HRESULT STDMETHODCALLTYPE Present1(UINT interval, UINT flags, const DXGI_PRESENT_PARAMETERS *parameters) override;
    BOOL STDMETHODCALLTYPE IsTemporaryMonoSupported() override { return FALSE; }
    HRESULT STDMETHODCALLTYPE GetRestrictToOutput(IDXGIOutput **out) override
    {
        if (!out) return DXGI_ERROR_INVALID_CALL;
        *out = NULL;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetBackgroundColor(const DXGI_RGBA *value) override
    {
        if (FAILED(DxgiCheckBackgroundColor(value))) return DXGI_ERROR_INVALID_CALL;
        background = *value;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetBackgroundColor(DXGI_RGBA *out) override
    {
        if (!out) return DXGI_ERROR_INVALID_CALL;
        *out = background;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetRotation(DXGI_MODE_ROTATION rotation) override
    {
        HRESULT hr = DxgiCheckRotation(desc.SwapEffect, composition, rotation);
        if (hr != S_OK) return hr;
        AcquireSRWLockExclusive(&lock);
        this->rotation = rotation;
        ReleaseSRWLockExclusive(&lock);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRotation(DXGI_MODE_ROTATION *out) override
    {
        AcquireSRWLockShared(&lock);
        HRESULT hr = DxgiGetRotation(desc.SwapEffect, rotation, out);
        ReleaseSRWLockShared(&lock);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE SetSourceSize(UINT width, UINT height) override
    {
        AcquireSRWLockExclusive(&lock);
        HRESULT hr = width > desc.Width || height > desc.Height ? DXGI_ERROR_INVALID_CALL : S_OK;
        if (hr == S_OK)
        {
            source_width = width;
            source_height = height;
        }
        ReleaseSRWLockExclusive(&lock);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE GetSourceSize(UINT *width, UINT *height) override
    {
        if (!width || !height) return DXGI_ERROR_INVALID_CALL;
        AcquireSRWLockShared(&lock);
        *width = source_width;
        *height = source_height;
        ReleaseSRWLockShared(&lock);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetMaximumFrameLatency(UINT value) override
    {
        if (!latency || !value || value > NATIVE12_MAX_CHAIN_LATENCY) return DXGI_ERROR_INVALID_CALL;
        AcquireSRWLockExclusive(&lock);
        if (value > latency_max) ReleaseSemaphore(latency, value - latency_max, NULL);
        latency_max = value;
        ReleaseSRWLockExclusive(&lock);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMaximumFrameLatency(UINT *out) override
    {
        if (!latency || !out) return DXGI_ERROR_INVALID_CALL;
        *out = latency_max;
        return S_OK;
    }
    HANDLE STDMETHODCALLTYPE GetFrameLatencyWaitableObject() override
    {
        HANDLE handle = NULL;
        if (!latency || !DuplicateHandle(GetCurrentProcess(), latency, GetCurrentProcess(), &handle, 0, FALSE,
                DUPLICATE_SAME_ACCESS))
            return NULL;
        return handle;
    }
    HRESULT STDMETHODCALLTYPE SetMatrixTransform(const DXGI_MATRIX_3X2_F *) override { return DXGI_ERROR_INVALID_CALL; }
    HRESULT STDMETHODCALLTYPE GetMatrixTransform(DXGI_MATRIX_3X2_F *) override { return DXGI_ERROR_INVALID_CALL; }
    UINT STDMETHODCALLTYPE GetCurrentBackBufferIndex() override { return current; }
    HRESULT STDMETHODCALLTYPE CheckColorSpaceSupport(DXGI_COLOR_SPACE_TYPE color_space, UINT *support) override
    {
        if (!support) return E_INVALIDARG;
        *support = DxgiIsColorSpaceSupported(desc, composition, color_space)
                ? DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetColorSpace1(DXGI_COLOR_SPACE_TYPE color_space) override
    {
        AcquireSRWLockExclusive(&lock);
        HRESULT hr = DxgiIsColorSpaceSupported(desc, composition, color_space) ? S_OK : E_INVALIDARG;
        if (hr == S_OK) this->color_space = color_space;
        ReleaseSRWLockExclusive(&lock);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE ResizeBuffers1(UINT count, UINT width, UINT height, DXGI_FORMAT format, UINT flags,
            const UINT *node_masks, IUnknown *const *queues) override
    {
        UINT nodes = device->GetNodeCount();
        UINT used = count ? count : desc.BufferCount;
        if (!node_masks || !queues) return DXGI_ERROR_INVALID_CALL;
        for (UINT i = 0; i < used; ++i)
        {
            UINT mask = node_masks[i];
            if (!queues[i] || !mask || (mask & (mask - 1)) || (nodes < 32 && mask >= (1u << nodes)))
                return DXGI_ERROR_INVALID_CALL;
        }
        return ResizeBuffers(count, width, height, format, flags);
    }
    HRESULT STDMETHODCALLTYPE SetHDRMetaData(DXGI_HDR_METADATA_TYPE type, UINT size, void *data) override
    {
        /* TODO: hand the metadata to a high dynamic range output; it is checked and dropped */
        switch (type)
        {
            case DXGI_HDR_METADATA_TYPE_NONE: return size ? E_INVALIDARG : S_OK;
            case DXGI_HDR_METADATA_TYPE_HDR10: return size == sizeof(DXGI_HDR_METADATA_HDR10) && data ? S_OK : E_INVALIDARG;
            case DXGI_HDR_METADATA_TYPE_HDR10PLUS: return size == sizeof(DXGI_HDR_METADATA_HDR10PLUS) && data ? S_OK : E_INVALIDARG;
            default: return E_INVALIDARG;
        }
    }
};

static UINT32 Native12Unorm8(UINT32 value, UINT32 max)
{
    return (value * 255 + max / 2) / max;
}

static float Native12HalfToFloat(USHORT half)
{
    UINT32 sign = static_cast<UINT32>(half & 0x8000) << 16, exponent = (half >> 10) & 0x1f, mantissa = half & 0x3ff;
    UINT32 bits;
    if (exponent == 0x1f) bits = sign | 0x7f800000 | (mantissa << 13);
    else if (exponent) bits = sign | ((exponent + 112) << 23) | (mantissa << 13);
    else if (!mantissa) bits = sign;
    else
    {
        exponent = 113;
        while (!(mantissa & 0x400))
        {
            mantissa <<= 1;
            --exponent;
        }
        bits = sign | (exponent << 23) | ((mantissa & 0x3ff) << 13);
    }
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static INIT_ONCE native12_srgb_once = INIT_ONCE_STATIC_INIT;
static BYTE native12_srgb_table[4096];

static BOOL CALLBACK Native12InitSrgbTable(INIT_ONCE *, void *, void **)
{
    for (UINT i = 0; i < ARRAYSIZE(native12_srgb_table); ++i)
    {
        double linear = i / 4095.0;
        double encoded = linear <= 0.0031308 ? linear * 12.92 : 1.055 * pow(linear, 1.0 / 2.4) - 0.055;
        native12_srgb_table[i] = static_cast<BYTE>(encoded * 255.0 + 0.5);
    }
    return TRUE;
}

static UINT32 Native12LinearToSrgb8(float value)
{
    if (!(value > 0.0f)) return 0;
    if (value >= 1.0f) return 255;
    return native12_srgb_table[static_cast<UINT>(value * 4095.0f + 0.5f)];
}

static UINT32 Native12FloatToUnorm8(float value)
{
    if (!(value > 0.0f)) return 0;
    if (value >= 1.0f) return 255;
    return static_cast<UINT32>(value * 255.0f + 0.5f);
}

static INIT_ONCE native12_unorm10_once = INIT_ONCE_STATIC_INIT;
static BYTE native12_unorm10_table[1024];
static BYTE native12_unorm2_table[4];
static INIT_ONCE native12_half_once = INIT_ONCE_STATIC_INIT;
static BYTE native12_half_srgb_table[65536];
static BYTE native12_half_unorm_table[65536];

static BOOL CALLBACK Native12InitHalfTables(INIT_ONCE *, void *, void **)
{
    InitOnceExecuteOnce(&native12_srgb_once, Native12InitSrgbTable, NULL, NULL);
    for (UINT i = 0; i < ARRAYSIZE(native12_half_srgb_table); ++i)
    {
        float value = Native12HalfToFloat(static_cast<USHORT>(i));
        native12_half_srgb_table[i] = static_cast<BYTE>(Native12LinearToSrgb8(value));
        native12_half_unorm_table[i] = static_cast<BYTE>(Native12FloatToUnorm8(value));
    }
    return TRUE;
}

static BOOL CALLBACK Native12InitUnormTables(INIT_ONCE *, void *, void **)
{
    for (UINT i = 0; i < ARRAYSIZE(native12_unorm10_table); ++i)
        native12_unorm10_table[i] = static_cast<BYTE>(Native12Unorm8(i, 0x3ff));
    for (UINT i = 0; i < ARRAYSIZE(native12_unorm2_table); ++i)
        native12_unorm2_table[i] = static_cast<BYTE>(Native12Unorm8(i, 3));
    return TRUE;
}

/* TODO: color spaces other than the format default (SetColorSpace1) are not converted */
static HRESULT Native12ConvertForeign(DXGI_FORMAT format, const BYTE *source, UINT row_pitch, UINT width, UINT height,
        BYTE *target, UINT target_pitch, UINT target_width, UINT target_height)
{
    UINT texel_size = format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4;
    UINT *columns = static_cast<UINT *>(HeapAlloc(GetProcessHeap(), 0, target_width * sizeof(*columns)));
    if (!columns) return E_OUTOFMEMORY;
    for (UINT x = 0; x < target_width; ++x)
        columns[x] = static_cast<UINT>(static_cast<UINT64>(x) * width / target_width * texel_size);
    if (format == DXGI_FORMAT_R10G10B10A2_UNORM) InitOnceExecuteOnce(&native12_unorm10_once, Native12InitUnormTables, NULL, NULL);
    if (format == DXGI_FORMAT_R16G16B16A16_FLOAT) InitOnceExecuteOnce(&native12_half_once, Native12InitHalfTables, NULL, NULL);
    for (UINT y = 0; y < target_height; ++y)
    {
        const BYTE *row = source + static_cast<UINT64>(y) * height / target_height * row_pitch;
        UINT32 *out = reinterpret_cast<UINT32 *>(target + static_cast<SIZE_T>(y) * target_pitch);
        UINT32 pixel;
        switch (format)
        {
            case DXGI_FORMAT_R8G8B8A8_UNORM:
                for (UINT x = 0; x < target_width; ++x)
                {
                    pixel = *reinterpret_cast<const UINT32 *>(row + columns[x]);
                    out[x] = (pixel & 0xff00ff00) | ((pixel >> 16) & 0xff) | ((pixel & 0xff) << 16);
                }
                break;
            case DXGI_FORMAT_R10G10B10A2_UNORM:
                for (UINT x = 0; x < target_width; ++x)
                {
                    pixel = *reinterpret_cast<const UINT32 *>(row + columns[x]);
                    out[x] = native12_unorm10_table[(pixel >> 20) & 0x3ff] | native12_unorm10_table[(pixel >> 10) & 0x3ff] << 8
                            | static_cast<UINT32>(native12_unorm10_table[pixel & 0x3ff]) << 16
                            | static_cast<UINT32>(native12_unorm2_table[pixel >> 30]) << 24;
                }
                break;
            case DXGI_FORMAT_R16G16B16A16_FLOAT:
                for (UINT x = 0; x < target_width; ++x)
                {
                    const USHORT *channels = reinterpret_cast<const USHORT *>(row + columns[x]);
                    out[x] = native12_half_srgb_table[channels[2]] | native12_half_srgb_table[channels[1]] << 8
                            | static_cast<UINT32>(native12_half_srgb_table[channels[0]]) << 16
                            | static_cast<UINT32>(native12_half_unorm_table[channels[3]]) << 24;
                }
                break;
            default:
                if (width == target_width)
                    memcpy(out, row, static_cast<SIZE_T>(target_width) * sizeof(*out));
                else
                    for (UINT x = 0; x < target_width; ++x)
                        out[x] = *reinterpret_cast<const UINT32 *>(row + columns[x]);
                break;
        }
    }
    HeapFree(GetProcessHeap(), 0, columns);
    return S_OK;
}

void Native12SwapChain::ReleaseBuffers()
{
    for (UINT i = 0; i < ARRAYSIZE(scanout_done); ++i)
    {
        for (auto &reader : release_waits[i].readers)
        {
            if (reader) CloseThreadpoolWait(reader);
            reader = NULL;
        }
        if (scanout_done[i]) CloseHandle(scanout_done[i]);
        scanout_done[i] = NULL;
    }
    for (UINT i = 0; i < NATIVE12_SWAPCHAIN_SURFACES; ++i)
    {
        if (buffers[i]) buffers[i]->Release();
        buffers[i] = NULL;
        if (shares[i]) CloseHandle(shares[i]);
        shares[i] = NULL;
        if (release_events[i]) CloseHandle(release_events[i]);
        release_events[i] = NULL;
    }
}

HRESULT Native12SwapChain::ChangeMode(IDXGIOutput *output, const DXGI_MODE_DESC &requested)
{
    DXGI_OUTPUT_DESC output_desc;
    HRESULT hr = output->GetDesc(&output_desc);
    if (FAILED(hr)) return hr;
    DXGI_MODE_DESC closest = {};
    if (FAILED(output->FindClosestMatchingMode(&requested, &closest, NULL))) closest = requested;
    if (fullscreen_mode && lstrcmpiW(fullscreen_device, output_desc.DeviceName)) RestoreMode();
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    mode.dmPelsWidth = closest.Width;
    mode.dmPelsHeight = closest.Height;
    LONG changed = DISP_CHANGE_BADMODE;
    if (closest.RefreshRate.Numerator && closest.RefreshRate.Denominator)
    {
        mode.dmFields |= DM_DISPLAYFREQUENCY;
        mode.dmDisplayFrequency = (closest.RefreshRate.Numerator + closest.RefreshRate.Denominator / 2)
                / closest.RefreshRate.Denominator;
        changed = ChangeDisplaySettingsExW(output_desc.DeviceName, &mode, NULL, CDS_FULLSCREEN, NULL);
        mode.dmFields &= ~DM_DISPLAYFREQUENCY;
    }
    if (changed != DISP_CHANGE_SUCCESSFUL)
        changed = ChangeDisplaySettingsExW(output_desc.DeviceName, &mode, NULL, CDS_FULLSCREEN, NULL);
    if (changed != DISP_CHANGE_SUCCESSFUL) return DXGI_ERROR_NOT_CURRENTLY_AVAILABLE;
    lstrcpynW(fullscreen_device, output_desc.DeviceName, ARRAYSIZE(fullscreen_device));
    fullscreen_mode = true;
    return S_OK;
}

HRESULT Native12SwapChain::SetupFullscreenWindow(int x, int y, int width, int height)
{
    if (!IsWindow(window)) return DXGI_ERROR_NOT_CURRENTLY_AVAILABLE;
    Native12WindowState *state = new Native12WindowState;
    if (!state) return E_OUTOFMEMORY;
    windowed_style = GetWindowLongW(window, GWL_STYLE);
    windowed_exstyle = GetWindowLongW(window, GWL_EXSTYLE);
    fullscreen_layout = true;
    state->window = window;
    state->after = HWND_TOPMOST;
    state->x = x;
    state->y = y;
    state->width = width;
    state->height = height;
    state->flags = SWP_FRAMECHANGED | SWP_NOACTIVATE;
    state->style = Native12FullscreenStyle(windowed_style);
    state->exstyle = Native12FullscreenExStyle(windowed_exstyle);
    state->set_style = true;
    state->foreground = true;
    Native12SetWindowState(state);
    return S_OK;
}

void Native12SwapChain::RestoreWindow(const RECT *rect)
{
    if (!fullscreen_layout) return;
    fullscreen_layout = false;
    Native12WindowState *state = new Native12WindowState;
    if (!state) return;
    state->window = window;
    state->foreground = false;
    state->after = (windowed_exstyle & WS_EX_TOPMOST) ? HWND_TOPMOST : HWND_NOTOPMOST;
    state->flags = SWP_FRAMECHANGED | SWP_NOACTIVATE | ((windowed_style & WS_VISIBLE) ? SWP_SHOWWINDOW : SWP_HIDEWINDOW);
    LONG style = GetWindowLongW(window, GWL_STYLE);
    LONG exstyle = GetWindowLongW(window, GWL_EXSTYLE);
    windowed_style ^= (windowed_style ^ style) & WS_VISIBLE;
    windowed_exstyle ^= (windowed_exstyle ^ exstyle) & WS_EX_TOPMOST;
    state->style = windowed_style;
    state->exstyle = windowed_exstyle;
    state->set_style = style == Native12FullscreenStyle(windowed_style) && exstyle == Native12FullscreenExStyle(windowed_exstyle);
    if (rect)
    {
        state->x = rect->left;
        state->y = rect->top;
        state->width = rect->right - rect->left;
        state->height = rect->bottom - rect->top;
    }
    else
    {
        state->x = state->y = state->width = state->height = 0;
        state->flags |= SWP_NOMOVE | SWP_NOSIZE;
    }
    Native12SetWindowState(state);
}

static LRESULT CALLBACK Native12AltEnterProc(int code, WPARAM wparam, LPARAM lparam)
{
    const MSG *msg = reinterpret_cast<const MSG *>(lparam);
    if (code == HC_ACTION && wparam == PM_REMOVE && msg->message == WM_SYSKEYDOWN
            && msg->wParam == VK_RETURN && (msg->lParam & (KF_ALTDOWN << 16)))
    {
        Native12SwapChain *chain;
        AcquireSRWLockShared(&native12_alt_enter_lock);
        for (chain = native12_alt_enter_chains; chain; chain = chain->alt_enter_next)
            if (chain->window == msg->hwnd && chain->TryAddRef()) break;
        ReleaseSRWLockShared(&native12_alt_enter_lock);
        if (chain)
        {
            chain->ToggleFullscreen();
            chain->Release();
        }
    }
    return CallNextHookEx(NULL, code, wparam, lparam);
}

void Native12SwapChain::RegisterAltEnter()
{
    DWORD process = 0;
    DWORD thread = GetWindowThreadProcessId(window, &process);
    if (!thread || process != GetCurrentProcessId()) return;
    AcquireSRWLockExclusive(&native12_alt_enter_lock);
    Native12AltEnterHook *hook;
    for (hook = native12_alt_enter_hooks; hook; hook = hook->next)
        if (hook->thread == thread) break;
    if (!hook && (hook = new Native12AltEnterHook))
    {
        hook->thread = thread;
        hook->users = 0;
        if ((hook->hook = SetWindowsHookExW(WH_GETMESSAGE, Native12AltEnterProc, NULL, thread)))
        {
            hook->next = native12_alt_enter_hooks;
            native12_alt_enter_hooks = hook;
        }
        else
        {
            delete hook;
            hook = NULL;
        }
    }
    if (hook)
    {
        ++hook->users;
        alt_enter_thread = thread;
        alt_enter_next = native12_alt_enter_chains;
        native12_alt_enter_chains = this;
        alt_enter_registered = true;
    }
    ReleaseSRWLockExclusive(&native12_alt_enter_lock);
}

void Native12SwapChain::UnregisterAltEnter()
{
    if (!alt_enter_registered) return;
    HHOOK unhook = NULL;
    AcquireSRWLockExclusive(&native12_alt_enter_lock);
    for (Native12SwapChain **link = &native12_alt_enter_chains; *link; link = &(*link)->alt_enter_next)
    {
        if (*link != this) continue;
        *link = alt_enter_next;
        break;
    }
    for (Native12AltEnterHook **link = &native12_alt_enter_hooks; *link; link = &(*link)->next)
    {
        Native12AltEnterHook *hook = *link;
        if (hook->thread != alt_enter_thread) continue;
        if (!--hook->users)
        {
            *link = hook->next;
            unhook = hook->hook;
            delete hook;
        }
        break;
    }
    alt_enter_registered = false;
    ReleaseSRWLockExclusive(&native12_alt_enter_lock);
    if (unhook) UnhookWindowsHookEx(unhook);
}

void Native12SwapChain::ToggleFullscreen()
{
    typedef BOOL (WINAPI *PFN_ASSOCIATION)(IDXGIFactory *, HWND, UINT *);
    static PFN_ASSOCIATION association;
    if (!association)
    {
        HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");
        if (dxgi) association = reinterpret_cast<PFN_ASSOCIATION>(GetProcAddress(dxgi, "RosDxgiGetWindowAssociation"));
    }
    UINT flags = 0;
    if (association && association(factory, window, &flags)
            && (flags & (DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES))) return;
    SetFullscreenState(fullscreen_desc.Windowed, NULL);
}

void Native12SwapChain::RestoreMode()
{
    if (!fullscreen_mode) return;
    ChangeDisplaySettingsExW(fullscreen_device, NULL, NULL, 0, NULL);
    fullscreen_mode = false;
}

bool Native12SwapChain::ForeignAdapter()
{
    if (foreign_known) return foreign;
    foreign = false;
    if (composition || !window || (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP)) return false;
    foreign_known = true;
    DXGI_ADAPTER_DESC adapter_desc;
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY);
    if (FAILED(device->adapter->GetDesc(&adapter_desc)) || !monitor
            || !GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO *>(&info))) return false;
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open = {};
    lstrcpynW(open.DeviceName, info.szDevice, ARRAYSIZE(open.DeviceName));
    if (D3DKMTOpenAdapterFromGdiDisplayName(&open) < 0) return false;
    D3DKMT_ADAPTERTYPE display_type = {};
    D3DKMT_QUERYADAPTERINFO query = {};
    query.hAdapter = open.hAdapter;
    query.Type = KMTQAITYPE_ADAPTERTYPE;
    query.pPrivateDriverData = &display_type;
    query.PrivateDriverDataSize = sizeof(display_type);
    bool display_renders = D3DKMTQueryAdapterInfo(&query) >= 0 && display_type.RenderSupported != 0;
    D3DKMT_CLOSEADAPTER close = {};
    close.hAdapter = open.hAdapter;
    D3DKMTCloseAdapter(&close);
    if (open.AdapterLuid.LowPart == adapter_desc.AdapterLuid.LowPart
            && open.AdapterLuid.HighPart == adapter_desc.AdapterLuid.HighPart)
        return false;
    {
        /* BasicRender (SoftwareDevice) backs its swapchain with shareable
         * system-memory KMT allocations that DWM's ImportForeign reads on
         * composition cadence (~60 Hz), avoiding per-frame client readback. */
        D3DKMT_OPENADAPTERFROMLUID open_self = {};
        open_self.AdapterLuid = adapter_desc.AdapterLuid;
        if (D3DKMTOpenAdapterFromLuid(&open_self) >= 0)
        {
            D3DKMT_ADAPTERTYPE self_type = {};
            D3DKMT_QUERYADAPTERINFO self_query = {};
            self_query.hAdapter = open_self.hAdapter;
            self_query.Type = KMTQAITYPE_ADAPTERTYPE;
            self_query.pPrivateDriverData = &self_type;
            self_query.PrivateDriverDataSize = sizeof(self_type);
            bool is_software = D3DKMTQueryAdapterInfo(&self_query) >= 0 &&
                               self_type.SoftwareDevice != 0;
            D3DKMT_CLOSEADAPTER close_self = {};
            close_self.hAdapter = open_self.hAdapter;
            D3DKMTCloseAdapter(&close_self);
            if (is_software)
                return false;
        }
    }
    if (!display_renders && factory)
    {
        IDXGIAdapter *first_adapter = NULL;
        DXGI_ADAPTER_DESC first_desc = {};
        if (SUCCEEDED(factory->EnumAdapters(0, &first_adapter)))
        {
            bool same = SUCCEEDED(first_adapter->GetDesc(&first_desc))
                    && first_desc.AdapterLuid.LowPart == adapter_desc.AdapterLuid.LowPart
                    && first_desc.AdapterLuid.HighPart == adapter_desc.AdapterLuid.HighPart;
            first_adapter->Release();
            if (same) return false;
        }
    }
    foreign = true;
    return foreign;
}

HRESULT Native12SwapChain::OpenForeignSurface(D3DKMT_HANDLE share)
{
    DWM_DX_SHARED_SURFACE_INFO info = {};
    D3DKMT_QUERYRESOURCEINFO query = {};
    query.hDevice = device->km_device;
    query.hGlobalShare = share;
    query.pPrivateRuntimeData = &info;
    query.PrivateRuntimeDataSize = sizeof(info);
    if (D3DKMTQueryResourceInfo(&query) < 0 || query.NumAllocations != 1 || query.PrivateRuntimeDataSize != sizeof(info)
            || info.Magic != DWM_DX_SURFACE_INFO_MAGIC || info.Version != DWM_DX_SURFACE_INFO_VERSION
            || info.Format != DWM_DX_FORMAT_B8G8R8A8_UNORM || !info.Width || !info.Height
            || info.Pitch / sizeof(UINT32) < info.Width) return DXGI_ERROR_UNSUPPORTED;
    void *resource_private = query.ResourcePrivateDriverDataSize
            ? HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, query.ResourcePrivateDriverDataSize) : NULL;
    void *total_private = query.TotalPrivateDriverDataSize
            ? HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, query.TotalPrivateDriverDataSize) : NULL;
    HRESULT hr = S_OK;
    if ((query.ResourcePrivateDriverDataSize && !resource_private) || (query.TotalPrivateDriverDataSize && !total_private))
        hr = E_OUTOFMEMORY;
    D3DDDI_OPENALLOCATIONINFO allocation = {};
    D3DKMT_OPENRESOURCE open = {};
    if (SUCCEEDED(hr))
    {
        open.hDevice = device->km_device;
        open.hGlobalShare = share;
        open.NumAllocations = 1;
        open.pOpenAllocationInfo = &allocation;
        open.pPrivateRuntimeData = &info;
        open.PrivateRuntimeDataSize = sizeof(info);
        open.pResourcePrivateDriverData = resource_private;
        open.ResourcePrivateDriverDataSize = query.ResourcePrivateDriverDataSize;
        open.pTotalPrivateDriverDataBuffer = total_private;
        open.TotalPrivateDriverDataBufferSize = query.TotalPrivateDriverDataSize;
        hr = Native12StatusToHresult(D3DKMTOpenResource(&open));
        if (SUCCEEDED(hr) && (!open.hResource || !allocation.hAllocation)) hr = E_FAIL;
    }
    if (resource_private) HeapFree(GetProcessHeap(), 0, resource_private);
    if (total_private) HeapFree(GetProcessHeap(), 0, total_private);
    if (FAILED(hr)) return hr;
    foreign_share = share;
    foreign_resource = open.hResource;
    foreign_allocation = allocation.hAllocation;
    foreign_width = info.Width;
    foreign_height = info.Height;
    foreign_pitch = info.Pitch;
    return S_OK;
}

void Native12SwapChain::CloseForeignSurface()
{
    if (foreign_resource)
    {
        D3DKMT_DESTROYALLOCATION destroy = {};
        destroy.hDevice = device->km_device;
        destroy.hResource = foreign_resource;
        D3DKMTDestroyAllocation(&destroy);
    }
    foreign_share = 0;
    foreign_resource = 0;
    foreign_allocation = 0;
}

HRESULT Native12SwapChain::OpenRecordList(UINT slot)
{
    ID3D12CommandAllocator *&allocator = record_allocator[slot];
    ID3D12GraphicsCommandList *&list = record_list[slot];
    HRESULT hr;

    if (!allocator && FAILED(hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
            __uuidof(ID3D12CommandAllocator), reinterpret_cast<void **>(&allocator)))) return hr;
    if (!list)
        return device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, NULL,
                __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&list));
    if (FAILED(hr = allocator->Reset())) return hr;
    return list->Reset(allocator, NULL);
}

static void Native12RecordCopy(ID3D12GraphicsCommandList *list, ID3D12Resource *source, ID3D12Resource *target)
{
    D3D12_RESOURCE_BARRIER barriers[2] = {};
    for (UINT i = 0; i < ARRAYSIZE(barriers); ++i)
    {
        barriers[i].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barriers[i].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barriers[i].Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    }
    barriers[0].Transition.pResource = source;
    barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    barriers[1].Transition.pResource = target;
    barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    list->ResourceBarrier(ARRAYSIZE(barriers), barriers);
    list->CopyResource(target, source);
    for (UINT i = 0; i < ARRAYSIZE(barriers); ++i)
    {
        barriers[i].Transition.StateBefore = barriers[i].Transition.StateAfter;
        barriers[i].Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    }
    list->ResourceBarrier(ARRAYSIZE(barriers), barriers);
}

/* A driver may render into memory the shared allocation does not name; its Present brings that allocation up to date. */
HRESULT Native12SwapChain::PresentToDriver(UINT slot, UINT buffer, ID3D12Resource *source)
{
    D3D12DDI_ARG_PRESENTSURFACE surface = {};
    D3D12DDIARG_PRESENT_0001 args = {};
    D3D12DDI_PRESENT_0051 output = {};
    D3D12DDI_PRESENT_CONTEXTS_0051 contexts = {};
    D3D12DDI_PRESENT_HWQUEUES_0051 hw_queues = {};
    HRESULT hr;

    if (!device->list_functions.pfnPresent && !source) return S_OK;
    if (FAILED(hr = OpenRecordList(slot))) return hr;
    if (source) Native12RecordCopy(record_list[slot], source, buffers[buffer]);
    if (!device->list_functions.pfnPresent)
    {
        if (FAILED(hr = record_list[slot]->Close())) return hr;
        ID3D12CommandList *lists[] = {record_list[slot]};
        queue->ExecuteCommandLists(1, lists);
        return S_OK;
    }
    surface.hSurface = static_cast<Native12Resource *>(buffers[buffer])->driver;
    args.phSurfacesToPresent = &surface;
    args.SurfacesToPresent = 1;
    args.Flags.Blt = 1;
    if (device->functions.pfnGetPresentPrivateDriverDataSize)
        args.PrivateDriverDataSize = device->functions.pfnGetPresentPrivateDriverDataSize(device->driver_device, &args);
    HeapFree(GetProcessHeap(), 0, record_data[slot]);
    record_data[slot] = args.PrivateDriverDataSize
            ? HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, args.PrivateDriverDataSize) : NULL;
    if (args.PrivateDriverDataSize && !record_data[slot])
    {
        record_list[slot]->Close();
        return E_OUTOFMEMORY;
    }
    args.pPrivateDriverData = record_data[slot];
    device->list_functions.pfnPresent(static_cast<Native12CommandList *>(record_list[slot])->driver,
            queue->driver, &args, &output, &contexts, &hw_queues);
    records[slot].context = HandleToULong(contexts.hContext);
    if (contexts.BroadcastContextCount || hw_queues.BroadcastQueueCount)
        records[slot].independent = false;
    if (FAILED(hr = record_list[slot]->Close())) return hr;
    if (output.AddedGpuWork || source)
    {
        ID3D12CommandList *lists[] = {record_list[slot]};
        queue->ExecuteCommandLists(1, lists);
    }
    return S_OK;
}

HRESULT Native12SwapChain::RecordReadBack(UINT slot, UINT buffer)
{
    ID3D12Resource *source = buffers[buffer];
    if (!source) return DXGI_ERROR_INVALID_CALL;
    D3D12_RESOURCE_DESC source_desc = source->GetDesc();
    HRESULT hr;
    if (readback_layout.Footprint.Width != source_desc.Width || readback_layout.Footprint.Height != source_desc.Height
            || readback_layout.Footprint.Format != source_desc.Format)
        device->GetCopyableFootprints(&source_desc, 0, 1, 0, &readback_layout, NULL, NULL, &readback_size);
    ID3D12Resource *&readback = record_readback[slot];
    if (readback && readback->GetDesc().Width != readback_size)
    {
        readback->Release();
        readback = NULL;
    }
    if (!readback)
    {
        D3D12_HEAP_PROPERTIES heap = {};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC buffer_desc = {};
        buffer_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer_desc.Width = readback_size;
        buffer_desc.Height = 1;
        buffer_desc.DepthOrArraySize = 1;
        buffer_desc.MipLevels = 1;
        buffer_desc.SampleDesc.Count = 1;
        buffer_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer_desc,
                D3D12_RESOURCE_STATE_COPY_DEST, NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&readback))))
            return hr;
    }
    if (FAILED(hr = OpenRecordList(slot))) return hr;
    ID3D12GraphicsCommandList *list = record_list[slot];
    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = source;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    list->ResourceBarrier(1, &barrier);
    D3D12_TEXTURE_COPY_LOCATION destination = {}, origin = {};
    destination.pResource = readback;
    destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    destination.PlacedFootprint = readback_layout;
    origin.pResource = source;
    origin.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    list->CopyTextureRegion(&destination, 0, 0, 0, &origin, NULL);
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    list->ResourceBarrier(1, &barrier);
    if (FAILED(hr = list->Close())) return hr;
    ID3D12CommandList *lists[] = {list};
    queue->ExecuteCommandLists(1, lists);
    if (FAILED(hr = SignalQueueFence())) return hr;
    records[slot].copy_value = copy_value;
    return S_OK;
}

HRESULT Native12SwapChain::ConvertReadBack(ID3D12Resource *readback, UINT width_limit, UINT height_limit, BYTE *target,
        UINT target_pitch, UINT target_width, UINT target_height)
{
    void *mapped = NULL;
    D3D12_RANGE range = {0, static_cast<SIZE_T>(readback_size)};
    HRESULT hr = readback->Map(0, &range, &mapped);
    if (FAILED(hr)) return hr;
    const BYTE *source = static_cast<const BYTE *>(mapped) + readback_layout.Offset;
    UINT width = readback_layout.Footprint.Width, height = readback_layout.Footprint.Height;
    DXGI_FORMAT format = readback_layout.Footprint.Format;
    if (format == DXGI_FORMAT_R16G16B16A16_FLOAT) InitOnceExecuteOnce(&native12_srgb_once, Native12InitSrgbTable, NULL, NULL);
    /* FIXME: a zero-size source region presents the whole buffer; Windows 11 does not show the new frame */
    if (width_limit && height_limit && (width_limit < width || height_limit < height))
    {
        width = width_limit;
        height = height_limit;
    }
    hr = Native12ConvertForeign(format, source, readback_layout.Footprint.RowPitch, width, height,
            target, target_pitch, target_width, target_height);
    D3D12_RANGE written = {0, 0};
    readback->Unmap(0, &written);
    return hr;
}

HRESULT Native12SwapChain::WriteForeign(RECT *rect, ID3D12Resource *readback, UINT width_limit, UINT height_limit)
{
    D3DKMT_LOCK lock_args = {};
    lock_args.hDevice = device->km_device;
    lock_args.hAllocation = foreign_allocation;
    lock_args.Flags.WriteOnly = 1;
    lock_args.Flags.LockEntire = 1;
    if (D3DKMTLock(&lock_args) < 0 || !lock_args.pData) return DXGI_ERROR_UNSUPPORTED;
    HRESULT hr = ConvertReadBack(readback, width_limit, height_limit, static_cast<BYTE *>(lock_args.pData), foreign_pitch,
            foreign_width, foreign_height);
    D3DKMT_UNLOCK unlock = {};
    unlock.hDevice = device->km_device;
    unlock.NumAllocations = 1;
    unlock.phAllocations = &foreign_allocation;
    D3DKMTUnlock(&unlock);
    if (SUCCEEDED(hr)) SetRect(rect, 0, 0, foreign_width, foreign_height);
    return hr;
}

HRESULT Native12SwapChain::WriteWindow(ID3D12Resource *readback, UINT width_limit, UINT height_limit)
{
    RECT client;
    if (!GetClientRect(window, &client) || client.right <= 0 || client.bottom <= 0) return S_OK;
    UINT width = static_cast<UINT>(client.right), height = static_cast<UINT>(client.bottom);
    if (width > ~0u / sizeof(UINT32) / height) return E_OUTOFMEMORY;
    BYTE *pixels = static_cast<BYTE *>(HeapAlloc(GetProcessHeap(), 0, static_cast<SIZE_T>(width) * height * sizeof(UINT32)));
    if (!pixels) return E_OUTOFMEMORY;
    HRESULT hr = ConvertReadBack(readback, width_limit, height_limit, pixels, width * sizeof(UINT32), width, height);
    if (SUCCEEDED(hr))
    {
        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = static_cast<LONG>(width);
        info.bmiHeader.biHeight = -static_cast<LONG>(height);
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        HDC dc = GetDC(window);
        if (!dc || !SetDIBitsToDevice(dc, 0, 0, width, height, 0, 0, 0, height, pixels, &info, DIB_RGB_COLORS))
            hr = E_FAIL;
        if (dc) ReleaseDC(window, dc);
    }
    HeapFree(GetProcessHeap(), 0, pixels);
    return hr;
}

HRESULT Native12SwapChain::PublishForeign(UINT slot)
{
    typedef HRESULT (WINAPI *GetSurface)(HWND, LUID, HMONITOR, DWORD, UINT *, HANDLE *, ULONGLONG *);
    typedef HRESULT (WINAPI *UpdateSurface)(HWND, ULONGLONG, DWORD, HMONITOR, const RECT *);
    static GetSurface get_surface;
    static UpdateSurface update_surface;
    if (!get_surface || !update_surface)
    {
        HMODULE dwmapi = LoadLibraryW(L"dwmapi.dll");
        if (!dwmapi) return HRESULT_FROM_WIN32(GetLastError());
        get_surface = reinterpret_cast<GetSurface>(GetProcAddress(dwmapi, reinterpret_cast<LPCSTR>(static_cast<ULONG_PTR>(100))));
        update_surface = reinterpret_cast<UpdateSurface>(GetProcAddress(dwmapi, reinterpret_cast<LPCSTR>(static_cast<ULONG_PTR>(101))));
        if (!get_surface || !update_surface) return DXGI_ERROR_UNSUPPORTED;
    }
    if (!DxgiIsFlipFormat(desc.Format)) return DXGI_ERROR_UNSUPPORTED;
    if (IsIconic(window)) return S_OK;
    UINT format = 0;
    HANDLE shared = NULL;
    ULONGLONG update = 0;
    HRESULT hr = get_surface(window, device->render_luid, NULL, 0, &format, &shared, &update);
    /* The render adapter cannot make the compositor's window surface: draw the frame into the window instead */
    if (hr == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED))
        return WriteWindow(record_readback[slot], records[slot].source_width, records[slot].source_height);
    /* FIXME: DWM composes only visible windows of the presenting process; it drops frames for the others */
    if (hr == S_FALSE || hr == E_ACCESSDENIED || hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)
            || hr == HRESULT_FROM_WIN32(ERROR_NOT_READY)) return S_OK;
    if (FAILED(hr)) return hr;
    D3DKMT_HANDLE share = static_cast<D3DKMT_HANDLE>(reinterpret_cast<ULONG_PTR>(shared));
    if (share != foreign_share)
    {
        CloseForeignSurface();
        hr = OpenForeignSurface(share);
    }
    RECT rect = {};
    if (SUCCEEDED(hr)) hr = WriteForeign(&rect, record_readback[slot], records[slot].source_width, records[slot].source_height);
    HRESULT update_hr = update_surface(window, update, FAILED(hr) ? DWM_DX_UPDATE_CANCEL : 0, NULL, FAILED(hr) ? NULL : &rect);
    return FAILED(hr) ? hr : update_hr;
}

void Native12SwapChain::ReleaseForeign()
{
    CloseForeignSurface();
    for (UINT i = 0; i < NATIVE12_SWAPCHAIN_RECORDS; ++i)
    {
        if (record_readback[i]) record_readback[i]->Release();
        if (record_list[i]) record_list[i]->Release();
        if (record_allocator[i]) record_allocator[i]->Release();
        HeapFree(GetProcessHeap(), 0, record_data[i]);
        if (record_events[i]) CloseHandle(record_events[i]);
        record_readback[i] = NULL;
        record_list[i] = NULL;
        record_allocator[i] = NULL;
        record_data[i] = NULL;
        record_events[i] = NULL;
    }
    if (copy_fence) copy_fence->Release();
    copy_fence = NULL;
}

HRESULT Native12SwapChain::AllocateBuffers(const DXGI_SWAP_CHAIN_DESC1 &requested, bool windowed)
{
    foreign_known = false;
    Native12Resource *created[NATIVE12_SWAPCHAIN_SURFACES] = {};
    HANDLE created_shares[NATIVE12_SWAPCHAIN_SURFACES] = {};
    HANDLE created_events[NATIVE12_SWAPCHAIN_SURFACES] = {};
    RXGK_PRIMARY_SET set = {};
    HRESULT hr = S_OK;

    if (requested.BufferCount < 2 || requested.BufferCount > NATIVE12_SWAPCHAIN_BUFFERS) return DXGI_ERROR_INVALID_CALL;
    /* TODO: stereo chains, whose two-slice buffers DWM cannot read; refused as an invalid call */
    if (requested.SampleDesc.Count != 1 || requested.Stereo) return DXGI_ERROR_INVALID_CALL;
    if (requested.SwapEffect != DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL && requested.SwapEffect != DXGI_SWAP_EFFECT_FLIP_DISCARD)
        return DXGI_ERROR_INVALID_CALL;
    if (!DxgiIsFlipFormat(requested.Format)) return DXGI_ERROR_INVALID_CALL;
    if (!device->register_resource || !device->get_resource_handles)
        return DXGI_ERROR_UNSUPPORTED;

    D3D12_HEAP_PROPERTIES properties = {};
    properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC texture = {};
    texture.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture.Width = requested.Width;
    texture.Height = requested.Height;
    texture.DepthOrArraySize = 1;
    texture.MipLevels = 1;
    texture.Format = requested.Format;
    texture.SampleDesc.Count = 1;
    texture.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    UINT tearing = (requested.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) ? NATIVE12_SWAPCHAIN_TEARING : 0;
    BOOL foreign_output = FALSE;
    D3DKMT_CURRENTDISPLAYMODE mode = {};
    BOOL display = windowed && window && !composition && NativeFlipCandidate(&requested) &&
            requested.BufferCount + tearing <= ARRAYSIZE(set.Allocations) &&
            NativeFlipOutput(window, &device->render_luid, &foreign_output, &requested, &mode);
    for (;;)
    {
        BOOL primary = FALSE;
        if (tearing && !display) tearing = NATIVE12_SWAPCHAIN_COMPOSED_TEARING;
        for (UINT n = 0; n < requested.BufferCount + tearing; ++n)
        {
            UINT i = n < requested.BufferCount ? n : NATIVE12_SWAPCHAIN_BUFFERS + n - requested.BufferCount;
            Native12ResourcePlan plan;
            hr = plan.Committed(device, &properties, Native12FlipHeap(display), &texture,
                    D3D12_RESOURCE_STATE_COMMON, NULL, NULL, true);
            if (FAILED(hr)) break;
            created[i] = Native12Resource::Allocate(device, plan.sizes.Resource);
            if (!created[i])
            {
                hr = E_OUTOFMEMORY;
                break;
            }
            D3DKMT_HANDLE allocation = 0;
            hr = created[i]->Initialize(plan, NULL, display ? &allocation : NULL, mode.VidPnSourceId);
            primary = allocation != 0;
            if (display) set.Allocations[n] = allocation;
            if (FAILED(hr) || (display && !primary)) break;
            hr = device->CreateSharedHandle(created[i], NULL, GENERIC_ALL, NULL, &created_shares[i]);
            if (FAILED(hr)) break;
            if (!created_shares[i])
            {
                hr = E_FAIL;
                break;
            }
            created_events[i] = CreateEventW(NULL, TRUE, TRUE, NULL);
            if (!created_events[i])
            {
                hr = HRESULT_FROM_WIN32(GetLastError());
                break;
            }
        }
        BOOL retry = NativeFlipRetry(&display, hr, primary);
        if (!retry && SUCCEEDED(hr)) break;
        for (UINT i = 0; i < NATIVE12_SWAPCHAIN_SURFACES; ++i)
        {
            if (created[i]) created[i]->Release();
            if (created_shares[i]) CloseHandle(created_shares[i]);
            if (created_events[i]) CloseHandle(created_events[i]);
            created[i] = NULL;
            created_shares[i] = created_events[i] = NULL;
        }
        if (!retry)
        {
            WARN("Failed to create %u x %u back buffers of format %#x, hr %#lx.\n", requested.Width, requested.Height,
                    requested.Format, hr);
            return hr;
        }
    }

    if (primaries.Count) StopWorker();
    RetirePublication();
    ReleaseBuffers();
    set.Device = device->km_device;
    set.Format = requested.Format;
    set.Count = display ? requested.BufferCount + tearing : 0;
    for (UINT n = 0; n < set.Count; ++n)
    {
        UINT i = n < requested.BufferCount ? n : NATIVE12_SWAPCHAIN_BUFFERS + n - requested.BufferCount;
        set.Shares[n] = HandleToULong(created_shares[i]);
        scanout_done[i] = CreateEventW(NULL, TRUE, TRUE, NULL);
        if (!scanout_done[i]) set.Count = 0;
        for (auto &reader : release_waits[i].readers)
        {
            reader = CreateThreadpoolWait(Native12ReaderDone, &release_waits[i], NULL);
            if (!reader) set.Count = 0;
        }
    }
    primaries = set;
    statistics.ClearLatch();
    for (UINT i = 0; i < NATIVE12_SWAPCHAIN_SURFACES; ++i)
    {
        if (!created[i]) continue;
        buffers[i] = created[i];
        shares[i] = created_shares[i];
        release_events[i] = created_events[i];
        TRACE("Surface %u: resource %p, share %p.\n", i, buffers[i], shares[i]);
    }
    desc = requested;
    source_width = desc.Width;
    source_height = desc.Height;
    current = 0;
    tearing_next = 0;
    tearing_count = tearing;
    return S_OK;
}

HRESULT Native12SwapChain::RetirePublication()
{
    if (composition)
    {
        if (dcomp_surface_token && dcomp_published)
        {
            DWM_DCOMP_EXCHANGE req = {};
            req.StructSize = sizeof(req);
            req.Op = DWM_DCOMP_OP_SURFACE_PUBLISH;
            req.SurfaceToken = dcomp_surface_token;
            req.Flags = DWM_DCOMP_SURFACE_CLEAR;
            NtUserCallOneParam(reinterpret_cast<DWORD_PTR>(&req), DWM_ROUTINE_DCOMP);
            dcomp_published = false;
        }
        DWORD started = GetTickCount();
        for (UINT i = 0; i < NATIVE12_SWAPCHAIN_SURFACES; ++i)
        {
            if (!release_events[i]) continue;
            DWORD elapsed = GetTickCount() - started;
            if (WaitForSingleObject(release_events[i], elapsed < NATIVE12_SWAPCHAIN_WAIT
                    ? NATIVE12_SWAPCHAIN_WAIT - elapsed : 0) != WAIT_OBJECT_0)
                return DXGI_ERROR_WAS_STILL_DRAWING;
        }
        return S_OK;
    }
    if (!publication.GlobalShare)
    {
        ReturnReservation();
        return S_OK;
    }
    DWM_DX_SURFACE_EXCHANGE exchange = publication;
    exchange.Action = DWM_DX_SURFACE_UNREGISTER;
    NTSTATUS status = static_cast<NTSTATUS>(NtUserCallOneParam(reinterpret_cast<DWORD_PTR>(&exchange),
            DWM_ROUTINE_DXSURFACE));
    HRESULT hr = status == STATUS_NOT_FOUND ? S_OK : Native12StatusToHresult(status);
    if (SUCCEEDED(hr))
    {
        ZeroMemory(&publication, sizeof(publication));
        InterlockedExchange(&surface_reserved, 0);
    }
    DWORD started = GetTickCount();
    for (UINT i = 0; i < NATIVE12_SWAPCHAIN_SURFACES && SUCCEEDED(hr); ++i)
    {
        if (!release_events[i]) continue;
        DWORD elapsed = GetTickCount() - started;
        if (WaitForSingleObject(release_events[i], elapsed < NATIVE12_SWAPCHAIN_WAIT
                ? NATIVE12_SWAPCHAIN_WAIT - elapsed : 0) != WAIT_OBJECT_0)
            hr = DXGI_ERROR_WAS_STILL_DRAWING;
    }
    return hr;
}

HRESULT Native12SwapChain::SignalQueueFence()
{
    HRESULT hr;
    if (!copy_fence && FAILED(hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence),
            reinterpret_cast<void **>(&copy_fence)))) return hr;
    return queue->Signal(copy_fence, ++copy_value);
}

/* Another queue of the device may wait for work that follows this frame, so only the presenting queue counts. */
HRESULT Native12SwapChain::SetEventAfterQueue(HANDLE event)
{
    HRESULT hr = SignalQueueFence();
    return FAILED(hr) ? hr : copy_fence->SetEventOnCompletion(copy_value, event);
}

HRESULT Native12SwapChain::WaitForQueue()
{
    if (!completion) completion = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!completion) return HRESULT_FROM_WIN32(GetLastError());
    HRESULT hr = SetEventAfterQueue(completion);
    if (FAILED(hr)) return hr;
    return WaitForSingleObject(completion, NATIVE12_SWAPCHAIN_WAIT) == WAIT_OBJECT_0
            ? S_OK : DXGI_ERROR_WAS_STILL_DRAWING;
}

HRESULT Native12SwapChain::PrepareExchange(UINT slot, UINT buffer)
{
    Native12PresentRecord &record = records[slot];
    HRESULT hr = S_OK;
    record.composition = composition;
    if (composition)
    {
        hr = EnsureDCompSurface();
        if (FAILED(hr)) return hr;
        DWM_DCOMP_EXCHANGE &req = record.dcomp_exchange;
        ZeroMemory(&req, sizeof(req));
        req.StructSize = sizeof(req);
        req.Op = DWM_DCOMP_OP_SURFACE_PUBLISH;
        req.SurfaceToken = dcomp_surface_token;
        req.AdapterLuid = device->render_luid;
        req.GlobalShare = HandleToULong(shares[buffer]);
        req.Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
        req.Info.Version = DWM_DX_SURFACE_INFO_VERSION_GPU;
        req.Info.Width = desc.Width;
        req.Info.Height = desc.Height;
        req.Info.Format = desc.Format;
        req.SourceWidth = source_width;
        req.SourceHeight = source_height;
        req.Flags = DWM_DCOMP_SURFACE_RETAINED | DWM_DCOMP_SURFACE_NT_HANDLE;
        if (desc.AlphaMode == DXGI_ALPHA_MODE_PREMULTIPLIED)
            req.Flags |= DWM_DCOMP_SURFACE_PREMULTIPLIED;
        else if (desc.AlphaMode == DXGI_ALPHA_MODE_STRAIGHT)
            req.Flags |= DWM_DCOMP_SURFACE_STRAIGHT_ALPHA;
        req.ReadyEvent = reinterpret_cast<ULONG_PTR>(release_events[buffer]);
    }
    else
    {
        DWM_DX_SURFACE_EXCHANGE &exchange = record.exchange;
        exchange.StructSize = sizeof(exchange);
        exchange.Action = DWM_DX_SURFACE_PUBLISH;
        exchange.Window = reinterpret_cast<ULONG_PTR>(window);
        exchange.AdapterLuid = device->render_luid;
        exchange.GlobalShare = HandleToULong(shares[buffer]);
        exchange.Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
        exchange.Info.Version = DWM_DX_SURFACE_INFO_VERSION_GPU;
        exchange.Info.Width = desc.Width;
        exchange.Info.Height = desc.Height;
        exchange.Info.Format = desc.Format;
        exchange.Flags = DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP | DWM_DX_PUBLISH_NT_HANDLE;
        if (desc.AlphaMode == DXGI_ALPHA_MODE_PREMULTIPLIED) exchange.Flags |= DWM_DX_PUBLISH_PREMULTIPLIED;
        /* FIXME: a zero-size source region presents the whole buffer; Windows 11 does not show the new frame */
        if (source_width && source_height && (source_width < desc.Width || source_height < desc.Height))
        {
            exchange.Flags |= DWM_DX_PUBLISH_SOURCE_REGION;
            exchange.SourceWidth = source_width;
            exchange.SourceHeight = source_height;
        }
        if (desc.Scaling == DXGI_SCALING_NONE) exchange.Flags |= DWM_DX_PUBLISH_UNSCALED;
        exchange.Rotation = rotation;
        exchange.ColorSpace = DwmDxColorSpaceSupported(desc.Format, color_space) ? color_space : 0;
        exchange.ReadyEvent = reinterpret_cast<ULONG_PTR>(release_events[buffer]);
        /* TODO: only the dirty rectangles; DWM shows the whole buffer */
        exchange.UpdateRect.right = desc.Width;
        exchange.UpdateRect.bottom = desc.Height;
    }
    if (!release_fences[buffer] && FAILED(hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence),
            reinterpret_cast<void **>(&release_fences[buffer])))) return hr;
    if (!record_events[slot] && !(record_events[slot] = CreateEventW(NULL, FALSE, FALSE, NULL)))
        return HRESULT_FROM_WIN32(GetLastError());
    if (FAILED(hr = SetEventAfterQueue(record_events[slot]))) return hr;
    record.release_value = ++release_values[buffer];
    return S_OK;
}

HRESULT Native12SwapChain::ReserveSurface()
{
    if (composition || ForeignAdapter() || InterlockedCompareExchange(&surface_reserved, 0, 0)) return S_OK;
    DWM_DX_SURFACE_EXCHANGE exchange = {};
    exchange.StructSize = sizeof(exchange);
    exchange.Action = DWM_DX_SURFACE_RESERVE;
    exchange.Window = reinterpret_cast<ULONG_PTR>(window);
    exchange.Flags = DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP;
    NTSTATUS status = static_cast<NTSTATUS>(NtUserCallOneParam(reinterpret_cast<DWORD_PTR>(&exchange),
            DWM_ROUTINE_DXSURFACE));
    if (status == STATUS_INSUFFICIENT_RESOURCES) return E_OUTOFMEMORY;
    if (status >= 0) InterlockedExchange(&surface_reserved, 1);
    return S_OK;
}

/* Nothing is published or queued, so the surface kept for the first frame goes back */
void Native12SwapChain::ReturnReservation()
{
    assert(!publication.GlobalShare && !record_count);
    assert(!display || WaitForSingleObject(display_idle, 0) == WAIT_OBJECT_0);
    if (!InterlockedExchange(&surface_reserved, 0)) return;
    DWM_DX_SURFACE_EXCHANGE exchange = {};
    exchange.StructSize = sizeof(exchange);
    exchange.Action = DWM_DX_SURFACE_UNREGISTER;
    exchange.Window = reinterpret_cast<ULONG_PTR>(window);
    NtUserCallOneParam(reinterpret_cast<DWORD_PTR>(&exchange), DWM_ROUTINE_DXSURFACE);
}

HRESULT Native12SwapChain::StartWorker()
{
    if (worker) return S_OK;
    if (!worker_wake) worker_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!worker_space) worker_space = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!worker_idle) worker_idle = CreateEventW(NULL, TRUE, TRUE, NULL);
    if (!worker_stop) worker_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!worker_copy) worker_copy = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!display_wake) display_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!display_idle) display_idle = CreateEventW(NULL, TRUE, TRUE, NULL);
    if (!display_stop) display_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!worker_wake || !worker_space || !worker_idle || !worker_stop || !worker_copy || !display_wake
            || !display_idle || !display_stop)
        return HRESULT_FROM_WIN32(GetLastError());
    if (!display && !(display = CreateThread(NULL, 0, DisplayMain, this, 0, NULL)))
        return HRESULT_FROM_WIN32(GetLastError());
    if (!(worker = CreateThread(NULL, 0, WorkerMain, this, 0, NULL))) return HRESULT_FROM_WIN32(GetLastError());
    return S_OK;
}

/* Lets the queued frames retire, or drops those whose GPU work does not retire in time. */
void Native12SwapChain::StopWorker()
{
    if (!worker && !display) return;
    if (worker)
    {
        if (WaitForSingleObject(worker_idle, NATIVE12_SWAPCHAIN_WAIT) != WAIT_OBJECT_0)
            WARN("Dropping %u queued frames.\n", record_count);
        SetEvent(worker_stop);
        WaitForSingleObject(worker, INFINITE);
        CloseHandle(worker);
        worker = NULL;
        ResetEvent(worker_stop);
    }
    WaitForSingleObject(display_idle, INFINITE);
    SetEvent(display_stop);
    WaitForSingleObject(display, INFINITE);
    CloseHandle(display);
    display = NULL;
    ResetEvent(display_stop);
    assert(!newest_waiting);
    for (UINT i = 0; i < NATIVE12_SWAPCHAIN_SURFACES; ++i)
    {
        for (auto reader : release_waits[i].readers)
        {
            if (!reader) continue;
            SetThreadpoolWait(reader, NULL, NULL);
            WaitForThreadpoolWaitCallbacks(reader, TRUE);
        }
        if (release_waits[i].wait) UnregisterWaitEx(release_waits[i].wait, INVALID_HANDLE_VALUE);
        release_waits[i].wait = NULL;
        if (release_fences[i]) release_fences[i]->Signal(release_values[i]);
    }
}

/* On Windows 11 a chain without a waitable object holds three frames, and a present that may wait goes on after two seconds. */
HRESULT Native12SwapChain::AcquireRecord(UINT flags, UINT *slot)
{
    DWORD start = GetTickCount();

    for (;;)
    {
        DWORD elapsed = GetTickCount() - start;
        UINT busy = 0;

        AcquireSRWLockExclusive(&record_lock);
        for (UINT i = 0; i < NATIVE12_SWAPCHAIN_RECORDS; ++i) busy += record_busy[i];
        bool full = !latency && busy >= NATIVE12_SWAPCHAIN_QUEUED_FRAMES
                && ((flags & DXGI_PRESENT_DO_NOT_WAIT) || elapsed < NATIVE12_SWAPCHAIN_FRAME_WAIT);
        for (UINT i = 0; i < NATIVE12_SWAPCHAIN_RECORDS && !full; ++i)
        {
            if (record_busy[i]) continue;
            record_busy[i] = true;
            ReleaseSRWLockExclusive(&record_lock);
            ZeroMemory(&records[i], sizeof(records[i]));
            *slot = i;
            return S_OK;
        }
        ReleaseSRWLockExclusive(&record_lock);
        if (flags & DXGI_PRESENT_DO_NOT_WAIT) return DXGI_ERROR_WAS_STILL_DRAWING;
        DWORD limit = full ? NATIVE12_SWAPCHAIN_FRAME_WAIT : NATIVE12_SWAPCHAIN_WAIT;
        if (elapsed >= limit) return DXGI_ERROR_WAS_STILL_DRAWING;
        WaitForSingleObject(worker_space, limit - elapsed);
    }
}

void Native12SwapChain::QueueRecord(UINT slot)
{
    AcquireSRWLockExclusive(&record_lock);
    record_order[(record_head + record_count) % NATIVE12_SWAPCHAIN_RECORDS] = slot;
    ++record_count;
    ResetEvent(worker_idle);
    ReleaseSRWLockExclusive(&record_lock);
    SetEvent(worker_wake);
}

void Native12SwapChain::FreeRecord(UINT slot)
{
    AcquireSRWLockExclusive(&record_lock);
    record_busy[slot] = false;
    ReleaseSRWLockExclusive(&record_lock);
    SetEvent(worker_space);
}

/* A queue that renders into a buffer again first waits until DWM no longer reads its last publication. */
void Native12SwapChain::ArmRelease(UINT buffer, UINT64 value, bool published)
{
    Native12ReleaseWait &wait = release_waits[buffer];
    if (wait.wait) UnregisterWaitEx(wait.wait, INVALID_HANDLE_VALUE);
    wait.wait = NULL;
    if (primaries.Count)
    {
        for (auto reader : wait.readers)
        {
            SetThreadpoolWait(reader, NULL, NULL);
            WaitForThreadpoolWaitCallbacks(reader, TRUE);
        }
        if (published)
        {
            wait.fence = release_fences[buffer];
            wait.value = value;
            InterlockedExchange(&wait.remaining, 2);
            SetThreadpoolWait(wait.readers[0], release_events[buffer], NULL);
            SetThreadpoolWait(wait.readers[1], scanout_done[buffer], NULL);
            return;
        }
    }
    wait.fence = release_fences[buffer];
    wait.value = value;
    if (published && RegisterWaitForSingleObject(&wait.wait, release_events[buffer], Native12ReleaseCallback, &wait,
            INFINITE, WT_EXECUTEONLYONCE))
        return;
    wait.wait = NULL;
    wait.fence->Signal(value);
}

/* Without a sync interval a complete frame waits for the display alone, and a newer one takes its place. */
void Native12SwapChain::ShowNewest(const Native12PresentRecord &record)
{
    assert(record.independent);
    assert(!record.interval);
    assert(!record.foreign);
    AcquireSRWLockExclusive(&record_lock);
    Native12PresentRecord older = newest;
    bool replaced = newest_waiting;
    newest = record;
    newest_waiting = true;
    ResetEvent(display_idle);
    ReleaseSRWLockExclusive(&record_lock);
    SetEvent(display_wake);
    if (!replaced) return;
    assert(older.buffer != record.buffer);
    ArmRelease(older.buffer, older.release_value, false);
}

/* One thread at a time runs this: the display thread, or the worker while no frame waits for the display. */
void Native12SwapChain::PublishRecord(const Native12PresentRecord &record, bool completed)
{
    HANDLE release = release_events[record.buffer];
    NTSTATUS status = STATUS_CANCELLED;
    if (completed && !record.composition && !record.exchange.Window) SetEvent(release);
    else if (completed)
    {
        ResetEvent(release);
        if (record.composition)
        {
            DWM_DCOMP_EXCHANGE dcomp = record.dcomp_exchange;
            status = static_cast<NTSTATUS>(NtUserCallOneParam(reinterpret_cast<DWORD_PTR>(&dcomp), DWM_ROUTINE_DCOMP));
            if (status >= 0) dcomp_published = true;
        }
        else
        {
            DWM_PRIMARY_PUBLICATION extended = {};
            extended.Exchange = record.exchange;
            if (record.independent)
            {
                extended.Exchange.Action = DWM_DX_SURFACE_PRIMARY;
                extended.Frame.Set = primaries;
                extended.Frame.Context = record.context;
                extended.Frame.Slot = record.buffer < NATIVE12_SWAPCHAIN_BUFFERS ? record.buffer
                        : desc.BufferCount + record.buffer - NATIVE12_SWAPCHAIN_BUFFERS;
                extended.Frame.Interval = record.interval;
                extended.Frame.Released = reinterpret_cast<ULONG_PTR>(scanout_done[record.buffer]);
            }
            status = static_cast<NTSTATUS>(NtUserCallOneParam(reinterpret_cast<DWORD_PTR>(&extended),
                    DWM_ROUTINE_DXSURFACE));
            if (status >= 0) publication = extended.Exchange;
            else InterlockedExchange(&surface_reserved, 0);
            if (status == DWM_PRIMARY_LATCHED) statistics.Latched(record.count, primaries.Device);
        }
        if (status < 0)
        {
            SetEvent(release);
            WARN("Frame was not published, status %#lx.\n", status);
        }
    }
    ArmRelease(record.buffer, record.release_value, completed && status >= 0);
}

void Native12SwapChain::DisplayLoop()
{
    HANDLE wake[2] = {display_stop, display_wake};
    for (;;)
    {
        AcquireSRWLockExclusive(&record_lock);
        bool waiting = newest_waiting;
        Native12PresentRecord record = newest;
        newest_waiting = false;
        if (!waiting) SetEvent(display_idle);
        ReleaseSRWLockExclusive(&record_lock);
        if (waiting) PublishRecord(record, true);
        else if (WaitForMultipleObjects(2, wake, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) return;
    }
}

/* Runs on the worker thread, which never takes the swap chain lock. */
void Native12SwapChain::CompleteRecord(UINT slot)
{
    Native12PresentRecord &record = records[slot];
    HANDLE done = record.foreign ? worker_copy : record_events[slot];
    if (record.foreign && FAILED(copy_fence->SetEventOnCompletion(record.copy_value, worker_copy))) done = NULL;
    HANDLE handles[2] = {worker_stop, done};
    bool completed = done && WaitForMultipleObjects(2, handles, FALSE, INFINITE) == WAIT_OBJECT_0 + 1;
    InterlockedIncrement(completed ? &frames_completed : &frames_dropped);
    if (done && !completed)
    {
        /* The dropped frame's signal can still arrive and must not complete the next frame waiting on this event. */
        HANDLE &pending = record.foreign ? worker_copy : record_events[slot];
        CloseHandle(pending);
        pending = NULL;
    }
    if (record.foreign)
    {
        HRESULT hr = completed ? PublishForeign(slot) : S_OK;
        if (FAILED(hr)) WARN("Cross-adapter frame was not published, hr %#lx.\n", hr);
    }
    else if (completed && record.independent && !record.interval && record.exchange.Window) ShowNewest(record);
    else
    {
        WaitForSingleObject(display_idle, INFINITE);
        PublishRecord(record, completed);
    }
    if (latency) ReleaseSemaphore(latency, 1, NULL);
}

void Native12SwapChain::WorkerLoop()
{
    HANDLE wake[2] = {worker_stop, worker_wake};
    for (;;)
    {
        UINT slot = 0;
        AcquireSRWLockExclusive(&record_lock);
        bool queued = record_count != 0;
        if (queued) slot = record_order[record_head];
        else SetEvent(worker_idle);
        ReleaseSRWLockExclusive(&record_lock);
        if (!queued)
        {
            if (WaitForMultipleObjects(2, wake, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) return;
            continue;
        }
        CompleteRecord(slot);
        AcquireSRWLockExclusive(&record_lock);
        record_head = (record_head + 1) % NATIVE12_SWAPCHAIN_RECORDS;
        --record_count;
        record_busy[slot] = false;
        ReleaseSRWLockExclusive(&record_lock);
        SetEvent(worker_space);
    }
}

bool Native12SwapChain::TryTakeTearingSurface(UINT slot, UINT *surface)
{
    UINT index = NATIVE12_SWAPCHAIN_BUFFERS + slot;
    if (release_fences[index] && release_fences[index]->GetCompletedValue() < release_values[index])
        return false;
    tearing_next = (slot + 1) % tearing_count;
    *surface = index;
    return true;
}

/* Tearing presents publish a copy, so the compositor never holds a back buffer and the next one is free at once. */
HRESULT Native12SwapChain::AcquireTearingSurface(UINT flags, UINT *surface)
{
    DWORD start = GetTickCount();

    assert(tearing_count);
    assert(tearing_count <= NATIVE12_SWAPCHAIN_TEARING);

    for (;;)
    {
        for (UINT i = 0; i < tearing_count; ++i)
        {
            UINT slot = (tearing_next + i) % tearing_count;
            if (!buffers[NATIVE12_SWAPCHAIN_BUFFERS + slot]) return DXGI_ERROR_INVALID_CALL;
            if (TryTakeTearingSurface(slot, surface)) return S_OK;
        }
        if (flags & DXGI_PRESENT_DO_NOT_WAIT) return DXGI_ERROR_WAS_STILL_DRAWING;
        if (!tearing_release && !(tearing_release = CreateEventW(NULL, FALSE, FALSE, NULL))) break;
        ResetEvent(tearing_release);
        bool armed = true;
        for (UINT i = 0; i < tearing_count && armed; ++i)
        {
            UINT slot = (tearing_next + i) % tearing_count;
            UINT index = NATIVE12_SWAPCHAIN_BUFFERS + slot;
            if (TryTakeTearingSurface(slot, surface)) return S_OK;
            if (tearing_armed[slot] != release_values[index])
            {
                armed = SUCCEEDED(release_fences[index]->SetEventOnCompletion(release_values[index], tearing_release));
                if (armed) tearing_armed[slot] = release_values[index];
            }
        }
        DWORD elapsed = GetTickCount() - start;
        if (!armed || elapsed >= NATIVE12_SWAPCHAIN_WAIT
                || WaitForSingleObject(tearing_release, NATIVE12_SWAPCHAIN_WAIT - elapsed) != WAIT_OBJECT_0)
            break;
    }
    *surface = NATIVE12_SWAPCHAIN_BUFFERS + tearing_next;
    tearing_next = (tearing_next + 1) % tearing_count;
    return queue->Wait(release_fences[*surface], release_values[*surface]);
}

HRESULT STDMETHODCALLTYPE Native12SwapChain::Present1(UINT interval, UINT flags,
        const DXGI_PRESENT_PARAMETERS *parameters)
{
    AcquireSRWLockShared(&lock);
    HRESULT hr = DxgiCheckPresent(desc, first_frame, interval, flags, parameters);
    ReleaseSRWLockShared(&lock);
    if (FAILED(hr)) return hr;
    bool tearing = (flags & DXGI_PRESENT_ALLOW_TEARING) != 0;
    if (tearing && (interval || !(desc.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) || !fullscreen_desc.Windowed))
        return DXGI_ERROR_INVALID_CALL;
    if (FocusLost())
    {
        if (!(flags & DXGI_PRESENT_TEST))
        {
            SetFullscreenState(FALSE, NULL);
            if (latency) ReleaseSemaphore(latency, 1, NULL);
        }
        return DXGI_STATUS_OCCLUDED;
    }
    if (flags & DXGI_PRESENT_TEST) return S_OK;
    if (FAILED(device->RefreshRemovedReason())) return DXGI_ERROR_DEVICE_REMOVED;

    AcquireSRWLockExclusive(&lock);
    if (composition && window && !IsWindow(window)) window = NULL;
    UINT slot = 0;
    hr = ReserveSurface();
    if (SUCCEEDED(hr)) hr = StartWorker();
    if (SUCCEEDED(hr)) hr = AcquireRecord(flags, &slot);
    if (SUCCEEDED(hr))
    {
        Native12PresentRecord &record = records[slot];
        record.buffer = current;
        record.interval = interval;
        record.count = present_count + 1;
        record.independent = primaries.Count && fullscreen_desc.Windowed;
        record.source_width = source_width;
        record.source_height = source_height;
        record.foreign = ForeignAdapter();
        if (record.foreign) hr = RecordReadBack(slot, current);
        else
        {
            UINT published = current;
            if (tearing) hr = AcquireTearingSurface(flags, &published);
            if (SUCCEEDED(hr)) hr = PresentToDriver(slot, published, tearing ? buffers[current] : NULL);
            record.buffer = published;
            if (SUCCEEDED(hr)) hr = PrepareExchange(slot, published);
        }
        if (SUCCEEDED(hr)) QueueRecord(slot);
        else FreeRecord(slot);
    }
    if (SUCCEEDED(hr))
    {
        first_frame = false;
        statistics.Presented(++present_count, true, interval);
        current = (current + 1) % desc.BufferCount;
        if (release_values[current]) hr = queue->Wait(release_fences[current], release_values[current]);
    }
    if (FAILED(hr))
    {
        AcquireSRWLockShared(&record_lock);
        bool idle = !record_count && (!display || WaitForSingleObject(display_idle, 0) == WAIT_OBJECT_0);
        ReleaseSRWLockShared(&record_lock);
        if (idle && !publication.GlobalShare) ReturnReservation();
    }
    if (FAILED(hr) && FAILED(device->RefreshRemovedReason())) hr = DXGI_ERROR_DEVICE_REMOVED;
    ReleaseSRWLockExclusive(&lock);
    return hr;
}

HRESULT STDMETHODCALLTYPE Native12SwapChain::ResizeBuffers(UINT count, UINT width, UINT height,
        DXGI_FORMAT format, UINT flags)
{
    AcquireSRWLockExclusive(&lock);
    HRESULT hr = DxgiCheckResize(desc.SwapEffect, desc.Flags, count, format, flags);
    if (FAILED(hr))
    {
        ReleaseSRWLockExclusive(&lock);
        return hr;
    }
    if (!primaries.Count) StopWorker();
    for (UINT i = 0; i < desc.BufferCount; ++i)
    {
        if (buffers[i] && buffers[i]->references != 1)
        {
            ReleaseSRWLockExclusive(&lock);
            return DXGI_ERROR_INVALID_CALL;
        }
    }
    DXGI_SWAP_CHAIN_DESC1 requested = desc;
    if (count) requested.BufferCount = count;
    if (format != DXGI_FORMAT_UNKNOWN) requested.Format = format;
    requested.Flags = flags;
    if (composition && (!width || !height))
    {
        ReleaseSRWLockExclusive(&lock);
        return E_INVALIDARG;
    }
    RECT client = {};
    if (!composition) GetClientRect(window, &client);
    if (!width || !height)
    {
        width = client.right > client.left ? client.right - client.left : 8;
        height = client.bottom > client.top ? client.bottom - client.top : 8;
    }
    requested.Width = width;
    requested.Height = height;
    hr = AllocateBuffers(requested, fullscreen_desc.Windowed);
    if (SUCCEEDED(hr)) first_frame = true;
    ReleaseSRWLockExclusive(&lock);
    return hr;
}

HRESULT STDMETHODCALLTYPE Native12CommandQueue::create_swapchain(IDXGIFactory *factory, HWND window,
        const DXGI_SWAP_CHAIN_DESC1 *desc, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC *fullscreen_desc,
        IDXGIOutput *output, IDXGISwapChain1 **out)
{
    if (!out) return E_INVALIDARG;
    *out = NULL;
    if (!factory || !desc) return E_INVALIDARG;
    if (output) FIXME("Restricting presentation to output %p is not supported.\n", output);
    if (this->desc.Type != D3D12_COMMAND_LIST_TYPE_DIRECT) return DXGI_ERROR_INVALID_CALL;
    if (desc->Flags & (DXGI_SWAP_CHAIN_FLAG_NONPREROTATED | DXGI_SWAP_CHAIN_FLAG_GDI_COMPATIBLE
            | DXGI_SWAP_CHAIN_FLAG_RESTRICTED_CONTENT | DXGI_SWAP_CHAIN_FLAG_RESTRICT_SHARED_RESOURCE_DRIVER
            | DXGI_SWAP_CHAIN_FLAG_DISPLAY_ONLY | DXGI_SWAP_CHAIN_FLAG_FOREGROUND_LAYER
            | DXGI_SWAP_CHAIN_FLAG_FULLSCREEN_VIDEO | DXGI_SWAP_CHAIN_FLAG_YUV_VIDEO)) return DXGI_ERROR_INVALID_CALL;

    if (!window && (!desc->Width || !desc->Height || (fullscreen_desc && !fullscreen_desc->Windowed)))
        return DXGI_ERROR_INVALID_CALL;

    Native12SwapChain *swapchain = new Native12SwapChain(this, factory, window);
    if (!swapchain) return E_OUTOFMEMORY;
    swapchain->composition = !window;
    if (fullscreen_desc) swapchain->fullscreen_desc = *fullscreen_desc;
    swapchain->fullscreen_desc.Windowed = TRUE;
    if (window) GetWindowRect(window, &swapchain->windowed_rect);
    DXGI_SWAP_CHAIN_DESC1 requested = *desc;
    RECT client = {};
    if (window) GetClientRect(window, &client);
    if (window && fullscreen_desc && !fullscreen_desc->Windowed)
    {
        MONITORINFO monitor = {};
        monitor.cbSize = sizeof(monitor);
        if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor)) client = monitor.rcMonitor;
    }
    if (!requested.Width || !requested.Height)
    {
        requested.Width = client.right > client.left ? client.right - client.left : 8;
        requested.Height = client.bottom > client.top ? client.bottom - client.top : 8;
    }
    HRESULT hr = swapchain->AllocateBuffers(requested, !fullscreen_desc || fullscreen_desc->Windowed);
    swapchain->statistics.Start(true);
    if (SUCCEEDED(hr) && swapchain->composition)
        hr = swapchain->EnsureDCompSurface();
    if (SUCCEEDED(hr) && (requested.Flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT))
    {
        swapchain->latency = CreateSemaphoreW(NULL, 1, LONG_MAX, NULL);
        if (!swapchain->latency) hr = HRESULT_FROM_WIN32(GetLastError());
    }
    if (SUCCEEDED(hr) && window && fullscreen_desc && !fullscreen_desc->Windowed)
        hr = swapchain->SetFullscreenState(TRUE, NULL);
    if (FAILED(hr))
    {
        swapchain->Release();
        return hr;
    }
    if (window) swapchain->RegisterAltEnter();
    *out = swapchain;
    return S_OK;
}
