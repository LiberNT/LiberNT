/*
 * PROJECT:     ReactX Direct3D 9
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Windowed presents through the desktop window manager's redirection surface
 * COPYRIGHT:   Copyright 2026 Justin Miller <justinmiller100@gmail.com>
 */

#include "device.hpp"

#include <dxgiformat.h>
#include <vector>

/* dwmapi hands out a window's redirection surface by ordinal only */
typedef HRESULT (WINAPI* PD9_GET_WINDOW_SURFACE)(HWND, LUID, HMONITOR, DWORD, DXGI_FORMAT*, HANDLE*, UINT64*);
typedef NTSTATUS (APIENTRY* PD9_CHECK_OCCLUSION)(const D3DKMT_CHECKOCCLUSION*);

static constexpr WORD D9GetWindowSurfaceOrdinal = 100;
static constexpr DWORD D9WindowSurfaceForBlt = 0x10;

static constexpr HRESULT D9DwmRedirected = 0x00263005;
static constexpr HRESULT D9DwmBltThroughGdi = 0x00263008;

static constexpr NTSTATUS D9StatusRedirectionOff = static_cast<NTSTATUS>(0xC01E0342);
static constexpr NTSTATUS D9StatusPresentOccluded = static_cast<NTSTATUS>(0xC01E0006);
static constexpr NTSTATUS D9StatusPresentDenied = static_cast<NTSTATUS>(0xC01E000D);
static constexpr NTSTATUS D9StatusDeviceGone = static_cast<NTSTATUS>(0xC01E0106);

static constexpr UINT D9FlipIntervalVersion = 0x2000;
static constexpr UINT D9PresentExtrasVersion = 0x5002;

static const struct
{
    DXGI_FORMAT Dxgi;
    D3DDDIFORMAT Direct3D;
} D9FormatPairs[] =
{
    { DXGI_FORMAT_B8G8R8A8_UNORM, D3DDDIFMT_A8R8G8B8 },
    { DXGI_FORMAT_B8G8R8X8_UNORM, D3DDDIFMT_X8R8G8B8 },
    { DXGI_FORMAT_R8G8B8A8_UNORM, D3DDDIFMT_A8B8G8R8 },
    { DXGI_FORMAT_B5G6R5_UNORM, D3DDDIFMT_R5G6B5 },
    { DXGI_FORMAT_B5G5R5A1_UNORM, D3DDDIFMT_A1R5G5B5 },
    { DXGI_FORMAT_R10G10B10A2_UNORM, D3DDDIFMT_A2B10G10R10 },
    { DXGI_FORMAT_R16G16B16A16_FLOAT, D3DDDIFMT_A16B16G16R16F },
};

static
DXGI_FORMAT
D9DxgiFromDirect3D(
    _In_ D3DDDIFORMAT Format)
{
    for (const auto& Pair : D9FormatPairs)
    {
        if (Pair.Direct3D == Format)
            return Pair.Dxgi;
    }
    return DXGI_FORMAT_UNKNOWN;
}

static
D3DDDIFORMAT
D9Direct3DFromDxgi(
    _In_ DXGI_FORMAT Format)
{
    for (const auto& Pair : D9FormatPairs)
    {
        if (Pair.Dxgi == Format)
            return Pair.Direct3D;
    }
    return D3DDDIFMT_UNKNOWN;
}

static
D3DKMT_HANDLE
D9KernelContext(
    _In_opt_ HANDLE Context)
{
    return static_cast<D3DKMT_HANDLE>(reinterpret_cast<ULONG_PTR>(Context));
}

static PD9_GET_WINDOW_SURFACE D9WindowSurface;

static
BOOL
CALLBACK
D9ResolveWindowSurface(
    _Inout_ PINIT_ONCE Once,
    _Inout_opt_ PVOID Parameter,
    _Out_opt_ PVOID* Context)
{
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll");

    if (Dwm != NULL)
        D9WindowSurface = reinterpret_cast<PD9_GET_WINDOW_SURFACE>(GetProcAddress(Dwm, MAKEINTRESOURCEA(D9GetWindowSurfaceOrdinal)));
    if (D9WindowSurface == nullptr)
        D9Trace(L"dwmapi has no window surface export, windowed presents go nowhere");
    return TRUE;
}

static
PD9_GET_WINDOW_SURFACE
D9WindowSurfaceExport(VOID)
{
    static INIT_ONCE Once = INIT_ONCE_STATIC_INIT;

    if (!InitOnceExecuteOnce(&Once, D9ResolveWindowSurface, nullptr, nullptr))
        return nullptr;
    return D9WindowSurface;
}

HRESULT
D9CheckOcclusion(
    _In_ HWND Window)
{
    static PD9_CHECK_OCCLUSION CheckOcclusion = reinterpret_cast<PD9_CHECK_OCCLUSION>(
        GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "D3DKMTCheckOcclusion"));
    D3DKMT_CHECKOCCLUSION Check = {};
    NTSTATUS Status;

    if (CheckOcclusion == nullptr)
        return S_OK;

    Check.hWindow = Window;
    Status = CheckOcclusion(&Check);
    if (Status == D9StatusPresentOccluded)
        return S_PRESENT_OCCLUDED;
    if (Status == STATUS_INVALID_PARAMETER)
        return D3DERR_INVALIDCALL;
    return NT_SUCCESS(Status) ? S_OK : D9HresultFromStatus(Status);
}

VOID
D9Device::ReleaseWindowSurface(VOID)
{
    if (WindowSurface == nullptr)
        return;

    if (WindowSurface->DriverResource != NULL)
    {
        DrainBatch();
        DeviceFunctions.pfnDestroyResource(DriverDevice, WindowSurface->DriverResource);
    }
    delete WindowSurface;
    WindowSurface = nullptr;
    WindowShare = 0;
}

HRESULT
D9Device::OpenWindowSurface(
    _In_ D3DKMT_HANDLE Share,
    _In_ D3DDDIFORMAT Format)
{
    const KmtThunks* Kmt = RxGetKmtThunks();
    D3DKMT_QUERYRESOURCEINFO Query = {};
    D3DKMT_OPENRESOURCE Open = {};
    D3DKMT_DESTROYALLOCATION Destroy = {};
    D3DDDIARG_OPENRESOURCE Args = {};
    std::vector<BYTE> Runtime;
    std::vector<BYTE> Driver;
    std::vector<BYTE> Total;
    std::vector<BYTE> Infos;
    D9Resource* Resource;
    NTSTATUS Status;
    HRESULT hr;

    if (WindowSurface != nullptr && WindowShare == Share)
        return S_OK;
    ReleaseWindowSurface();
    if (Share == 0)
        return S_OK;

    Query.hDevice = DeviceHandle;
    Query.hGlobalShare = Share;
    Status = Kmt->QueryResourceInfo(&Query);
    if (!NT_SUCCESS(Status))
    {
        D9Trace(L"D3DKMTQueryResourceInfo failed 0x%08lX for the window surface", Status);
        return D9HresultFromStatus(Status);
    }

    Runtime.resize(Query.PrivateRuntimeDataSize);
    Driver.resize(Query.ResourcePrivateDriverDataSize);
    Total.resize(Query.TotalPrivateDriverDataSize);
    Infos.resize(Query.NumAllocations * sizeof(D3DDDI_OPENALLOCATIONINFO));

    Open.hDevice = DeviceHandle;
    Open.hGlobalShare = Share;
    Open.NumAllocations = Query.NumAllocations;
    Open.pOpenAllocationInfo = reinterpret_cast<D3DDDI_OPENALLOCATIONINFO*>(Infos.data());
    Open.pPrivateRuntimeData = Runtime.data();
    Open.PrivateRuntimeDataSize = Query.PrivateRuntimeDataSize;
    Open.pResourcePrivateDriverData = Driver.data();
    Open.ResourcePrivateDriverDataSize = Query.ResourcePrivateDriverDataSize;
    Open.pTotalPrivateDriverDataBuffer = Total.data();
    Open.TotalPrivateDriverDataBufferSize = Query.TotalPrivateDriverDataSize;
    Status = Kmt->OpenResource(&Open);
    if (!NT_SUCCESS(Status))
    {
        D9Trace(L"D3DKMTOpenResource failed 0x%08lX for the window surface", Status);
        return D9HresultFromStatus(Status);
    }

    Resource = new (std::nothrow) D9Resource;
    if (Resource == nullptr)
    {
        Destroy.hDevice = DeviceHandle;
        Destroy.hResource = Open.hResource;
        Kmt->DestroyAllocation(&Destroy);
        return E_OUTOFMEMORY;
    }
    ZeroMemory(Resource, sizeof(*Resource));
    Resource->Format = Format;
    Resource->Pool = D3DDDIPOOL_VIDEOMEMORY;
    Resource->Flags.RenderTarget = TRUE;
    Resource->Flags.NotLockable = TRUE;
    Resource->Flags.SharedResource = TRUE;
    Resource->Flags.Texture = TRUE;
    Resource->KernelResource = Open.hResource;

    Args.NumAllocations = Open.NumAllocations;
    Args.pOpenAllocationInfo = Open.pOpenAllocationInfo;
    Args.hKMResource = Open.hResource;
    Args.pPrivateDriverData = Driver.data();
    Args.PrivateDriverDataSize = Query.ResourcePrivateDriverDataSize;
    Args.hResource = Resource;
    Args.Rotation = D3DDDI_ROTATION_IDENTITY;
    DrainBatch();
    hr = DeviceFunctions.pfnOpenResource != nullptr ? DeviceFunctions.pfnOpenResource(DriverDevice, &Args) : E_NOTIMPL;
    if (FAILED(hr))
    {
        D9Trace(L"UMD OpenResource failed 0x%08lX for the window surface", hr);
        Destroy.hDevice = DeviceHandle;
        Destroy.hResource = Open.hResource;
        Kmt->DestroyAllocation(&Destroy);
        delete Resource;
        return hr;
    }

    Resource->DriverResource = Args.hResource;
    WindowSurface = Resource;
    WindowShare = Share;
    return S_OK;
}

VOID
D9Device::FlushDriver(VOID)
{
    DrainBatch();
    if (UsesFlush1)
        DeviceFunctions.pfnFlush1(DriverDevice, 0);
    else
        DeviceFunctions.pfnFlush(DriverDevice);
}

typedef UINT (APIENTRY *PD9_QUERY_UNIQUENESS)(VOID);

static PD9_QUERY_UNIQUENESS D9DisplayUniqueness;

static
BOOL
CALLBACK
D9ResolveDisplayUniqueness(
    _Inout_ PINIT_ONCE Once,
    _Inout_opt_ PVOID Parameter,
    _Out_opt_ PVOID* Context)
{
    HMODULE Gdi = GetModuleHandleW(L"gdi32.dll");

    if (Gdi != NULL)
        D9DisplayUniqueness = reinterpret_cast<PD9_QUERY_UNIQUENESS>(GetProcAddress(Gdi, "GdiEntry13"));
    return TRUE;
}

UINT
D9QueryDisplayUniqueness(VOID)
{
    static INIT_ONCE Once = INIT_ONCE_STATIC_INIT;

    if (!InitOnceExecuteOnce(&Once, D9ResolveDisplayUniqueness, nullptr, nullptr) || D9DisplayUniqueness == nullptr)
        return 0;
    return D9DisplayUniqueness();
}

HRESULT
D9Device::NoteDisplayChange(
    _In_ HRESULT Presented)
{
    if (Presented != S_OK || Lost || D9QueryDisplayUniqueness() == DisplayUniqueness)
        return Presented;
    return S_PRESENT_MODE_CHANGED;
}

VOID
D9Device::QueuePendingPresent(VOID)
{
    D3DKMT_PRESENT* Slot;

    AcquireSRWLockExclusive(&PresentQueueLock);
    if (QueuedPresentCount == D9QueuedPresentLimit)
    {
        QueuedPresentFirst = (QueuedPresentFirst + 1) % D9QueuedPresentLimit;
        QueuedPresentCount -= 1;
    }
    Slot = &QueuedPresents[(QueuedPresentFirst + QueuedPresentCount) % D9QueuedPresentLimit];
    *Slot = PendingPresent;
    QueuedPresentCount += 1;
    ReleaseSRWLockExclusive(&PresentQueueLock);
}

BOOLEAN
D9Device::TakeQueuedPresent(
    _Out_ D3DKMT_PRESENT* Present)
{
    BOOLEAN Found = FALSE;

    AcquireSRWLockExclusive(&PresentQueueLock);
    if (QueuedPresentCount != 0)
    {
        *Present = QueuedPresents[QueuedPresentFirst];
        QueuedPresentFirst = (QueuedPresentFirst + 1) % D9QueuedPresentLimit;
        QueuedPresentCount -= 1;
        Found = TRUE;
    }
    ReleaseSRWLockExclusive(&PresentQueueLock);

    if (!Found)
    {
        ZeroMemory(Present, sizeof(*Present));
        return FALSE;
    }
    if (Present->SubRectCnt != 0)
        Present->pSrcSubRects = &Present->SrcRect;
    return TRUE;
}

HRESULT
D9Device::DriverPresent(
    _In_opt_ HANDLE SourceResource,
    _In_opt_ HANDLE TargetResource,
    _In_ UINT DriverFlags)
{
    UINT Interval = DriverVersion < D9FlipIntervalVersion ? 1 : 0;
    D3DDDIARG_PRESENTSURFACE Surface = {};
    D3DDDIARG_PRESENT1 Present1 = {};
    D3DDDIARG_PRESENT Present = {};
    HRESULT hr;

    /* A driver that threads reports the present from its worker after this call returns */
    PresentResult = S_OK;
    QueuePendingPresent();
    if (UsesFlush1)
    {
        Surface.hResource = SourceResource;
        Present1.phSrcResources = &Surface;
        Present1.SrcResources = 1;
        Present1.hDstResource = TargetResource;
        Present1.Flags.Value = DriverFlags;
        Present1.FlipInterval = static_cast<D3DDDI_FLIPINTERVAL_TYPE>(Interval);
        Present1.BackBufferMultiplicity = 1;
        hr = DdiPresent1(&Present1) ? S_OK : DeviceFunctions.pfnPresent1(DriverDevice, &Present1);
    }
    else
    {
        Present.hSrcResource = SourceResource;
        Present.hDstResource = TargetResource;
        Present.Flags.Value = DriverFlags;
        Present.FlipInterval = static_cast<D3DDDI_FLIPINTERVAL_TYPE>(Interval);
        hr = DeviceFunctions.pfnPresent(DriverDevice, &Present);
    }

    ZeroMemory(&PendingPresent, sizeof(PendingPresent));
    if (FAILED(hr))
    {
        D9Trace(L"UMD Present failed 0x%08lX", hr);
        return hr;
    }
    return PresentResult;
}

static
HRESULT
D9PresentResult(
    _In_ NTSTATUS Status,
    _In_ BOOLEAN IsEx)
{
    if (!IsEx)
        return D9HresultFromStatus(Status);

    switch (static_cast<ULONG>(Status))
    {
    case 0xC01E0000:
    case 0xC01E0006:
    case 0xC01E0007:
    case 0xC01E000B:
    case 0xC01E000F:
        return S_PRESENT_OCCLUDED;
    case 0xC01E0005:
        return S_PRESENT_MODE_CHANGED;
    default:
        D9Trace(L"D3DKMTPresent failed 0x%08lX", Status);
        return D9HresultFromStatus(Status);
    }
}

/* The driver always hears success; what the kernel said becomes the result of Present */
HRESULT
D9Device::NotePresentStatus(
    _In_ NTSTATUS Status)
{
    if (NT_SUCCESS(Status) || Status == D9StatusRedirectionOff || Status == D9StatusPresentDenied)
        return S_OK;

    if (Status == D9StatusDeviceGone || Status == STATUS_DEVICE_REMOVED)
    {
        Lost = TRUE;
        PresentResult = D3DERR_DEVICELOST;
        return S_OK;
    }
    PresentResult = D9PresentResult(Status, IsEx);
    return S_OK;
}

/* Scans a primary out through the kernel; windowed devices never set a mode, so the mode fields stay zero */
HRESULT
D9Device::SetDisplayModeCallback(
    _Inout_ D3DDDICB_SETDISPLAYMODE* Args)
{
    D3DKMT_SETDISPLAYMODE Mode = {};
    NTSTATUS Status;

    if (Lost)
        return S_OK;

    Mode.hDevice = DeviceHandle;
    Mode.hPrimaryAllocation = Args->hPrimaryAllocation;
    Status = RxGetKmtThunks()->SetDisplayMode(&Mode);
    if (NT_SUCCESS(Status))
        return S_OK;

    D9Trace(L"D3DKMTSetDisplayMode failed 0x%08lX", Status);
    if (Status == STATUS_GRAPHICS_INCOMPATIBLE_PRIVATE_FORMAT && DriverVersion >= 6)
    {
        Args->PrivateDriverFormatAttribute = Mode.PrivateDriverFormatAttribute;
        return D3DDDIERR_INCOMPATIBLEPRIVATEFORMAT;
    }
    return S_OK;
}

HRESULT
D9Device::PresentCallback(
    _Inout_ D3DDDICB_PRESENT* Args)
{
    D3DKMT_PRESENT Queued;
    D3DKMT_PRESENT* Present = &Queued;
    NTSTATUS Status;

    if (Lost)
        return S_OK;
    InterlockedExchange(&FlipQueued, 0);
    if (!TakeQueuedPresent(&Queued) || ((Present->Flags.Value & 7) == 0 && !Present->Flags.RedirectedFlip))
        return E_INVALIDARG;
    if (Adapter->Mapping)
        return MappedPresentCallback(Present);

    Present->hContext = DriverVersion <= 1 ? ContextHandle : D9KernelContext(Args->hContext);
    Present->hSource = Args->hSrcAllocation;
    Present->hDestination = Args->hDstAllocation;
    Present->BroadcastContextCount = 0;
    if (DriverVersion > 4 && Args->BroadcastContextCount <= D3DDDI_MAX_BROADCAST_CONTEXT)
    {
        Present->BroadcastContextCount = Args->BroadcastContextCount;
        for (UINT Index = 0; Index < Args->BroadcastContextCount; Index++)
            Present->BroadcastContext[Index] = D9KernelContext(Args->BroadcastContext[Index]);
    }
    if (DriverVersion >= D9PresentExtrasVersion)
    {
        Present->BroadcastSrcAllocation = Args->BroadcastSrcAllocation;
        Present->BroadcastDstAllocation = Args->BroadcastDstAllocation;
        Present->PrivateDriverDataSize = Args->PrivateDriverDataSize;
        Present->pPrivateDriverData = Args->pPrivateDriverData;
    }

    Status = RxGetKmtThunks()->Present(Present);
    if (DriverVersion >= D9PresentExtrasVersion)
        Args->bOptimizeForComposition = Present->bOptimizeForComposition;
    return NotePresentStatus(Status);
}

HRESULT
D9Device::SubmitPresentCallback(
    _Inout_ D3DDDICB_SUBMITPRESENTTOHWQUEUE* Args)
{
    D3DKMT_HANDLE Queues[D3DDDI_MAX_BROADCAST_CONTEXT + 1];
    D3DKMT_SUBMITPRESENTTOHWQUEUE Submit = {};
    D3DKMT_PRESENT Queued;
    D3DKMT_PRESENT* Present = &Queued;
    NTSTATUS Status;

    if (Lost)
        return S_OK;
    if (!TakeQueuedPresent(&Queued) || ((Present->Flags.Value & 7) == 0 && !Present->Flags.RedirectedFlip) ||
        Args->BroadcastHwQueueCount == 0 ||
        Args->BroadcastHwQueueCount > D3DDDI_MAX_BROADCAST_CONTEXT + 1)
    {
        return E_INVALIDARG;
    }
    InterlockedExchange(&FlipQueued, 0);
    if (RxGetKmtThunks()->SubmitPresentToHwQueue == nullptr)
        return E_NOTIMPL;

    for (UINT Index = 0; Index < Args->BroadcastHwQueueCount; Index++)
        Queues[Index] = D9KernelContext(Args->hHwQueues[Index]);

    Present->PrivateDriverDataSize = Args->PrivateDriverDataSize;
    Present->pPrivateDriverData = Args->pPrivateDriverData;
    Present->BroadcastContextCount = Args->BroadcastHwQueueCount - 1;
    Present->hSource = Args->BroadcastSrcAllocations[0];
    if (Args->BroadcastDstAllocations != nullptr)
        Present->hDestination = Args->BroadcastDstAllocations[0];
    if (Args->BroadcastHwQueueCount > 1)
    {
        Present->BroadcastSrcAllocation = Args->BroadcastSrcAllocations + 1;
        if (Args->BroadcastDstAllocations != nullptr)
            Present->BroadcastDstAllocation = Args->BroadcastDstAllocations + 1;
    }

    Submit.hHwQueues = Queues;
    Submit.PrivatePresentData = *Present;
    Status = RxGetKmtThunks()->SubmitPresentToHwQueue(&Submit);
    Args->bOptimizeForComposition = Submit.PrivatePresentData.bOptimizeForComposition;
    return NotePresentStatus(Status);
}

/* The mapping stays alive until GDI is done */
static HRESULT
D9PresentSoftwareBuffer(D9Device* Device, D9Resource* Source, HWND Window, const RECT* From, const RECT* To)
{
    const KmtThunks* Kmt = RxGetKmtThunks();
    D3DKMT_CREATEDCFROMMEMORY Create = {};
    D3DKMT_DESTROYDCFROMMEMORY Destroy = {};
    D3DLOCKED_RECT Locked = {};
    BOOLEAN Asynchronous = FALSE;

    if (!IsWindowVisible(Window) || IsIconic(Window))
        return S_OK;
    if (Kmt == nullptr || Kmt->CreateDCFromMemory == nullptr || Kmt->DestroyDCFromMemory == nullptr)
        return D3DERR_NOTAVAILABLE;
    if (static_cast<LONGLONG>(To->right) - To->left > MAXLONG ||
        static_cast<LONGLONG>(To->bottom) - To->top > MAXLONG)
        return D3DERR_INVALIDCALL;

    HDC Target = GetDC(Window);
    if (Target == NULL)
        return D3DERR_INVALIDCALL;
    HRESULT hr = Device->LockDriverSurface(Source, nullptr, D3DLOCK_READONLY, &Locked, &Asynchronous);
    if (SUCCEEDED(hr))
    {
        Create.pMemory = Locked.pBits;
        Create.Format = Source->Format;
        Create.Width = Source->Width;
        Create.Height = Source->Height;
        Create.Pitch = static_cast<UINT>(Locked.Pitch);
        Create.hDeviceDc = Target;

        NTSTATUS Status = Kmt->CreateDCFromMemory(&Create);
        if (NT_SUCCESS(Status))
        {
            if (!StretchBlt(Target, To->left, To->top, To->right - To->left, To->bottom - To->top,
                            Create.hDc, From->left, From->top, From->right - From->left,
                            From->bottom - From->top, SRCCOPY))
                hr = E_FAIL;
            GdiFlush();
            Destroy.hDc = Create.hDc;
            Destroy.hBitmap = Create.hBitmap;
            Status = Kmt->DestroyDCFromMemory(&Destroy);
        }
        if (!NT_SUCCESS(Status))
            hr = D9HresultFromStatus(Status);
        HRESULT Unlocked = Device->UnlockDriverSurface(Source, Asynchronous);
        if (SUCCEEDED(hr))
            hr = Unlocked;
    }
    ReleaseDC(Window, Target);
    return hr;
}

HRESULT
D9Device::PresentToWindow(
    _In_ D9Resource* Source,
    _In_ HWND Window,
    _In_ const RECT* From,
    _In_ const RECT* To,
    _In_ DWORD PresentFlags)
{
    PD9_GET_WINDOW_SURFACE GetWindowSurface = D9WindowSurfaceExport();
    DXGI_FORMAT Format = D9DxgiFromDirect3D(Source->Format);
    D3DKMT_PRESENT* Present = &PendingPresent;
    WINDOWINFO Info = {};
    HANDLE Share = NULL;
    UINT64 UpdateId = 0;
    HRESULT hr;

    if (GetWindowSurface == nullptr)
        return S_OK;

    hr = GetWindowSurface(Window, Adapter->AdapterLuid, NULL, D9WindowSurfaceForBlt, &Format, &Share, &UpdateId);
    if ((hr == HRESULT_FROM_NT(STATUS_DEVICE_NOT_READY) || hr == HRESULT_FROM_NT(STATUS_NOT_SUPPORTED)) &&
        Adapter->AdapterType.DisplaySupported && !Adapter->AdapterType.RenderSupported &&
        !(PresentFlags & D3DPRESENTFLAG_RESTRICTED_CONTENT))
    {
        FlushDriver();
        return D9PresentSoftwareBuffer(this, Source, Window, From, To);
    }
    if (FAILED(hr))
    {
        D9_TRACE_ONCE(L"DWM gave no redirection surface (0x%08lX)", hr);
        return S_OK;
    }

    /* Anything but a redirected window, or a redirected one without a surface, only learns whether it is seen */
    if ((Share != NULL && hr != D9DwmRedirected && hr != D9DwmBltThroughGdi) ||
        (Share == NULL && hr != D9DwmBltThroughGdi))
    {
        return D9CheckOcclusion(Window) == S_PRESENT_OCCLUDED ? S_PRESENT_OCCLUDED : S_OK;
    }
    if (hr == D9DwmBltThroughGdi)
        Share = NULL;

    hr = OpenWindowSurface(static_cast<D3DKMT_HANDLE>(reinterpret_cast<ULONG_PTR>(Share)), D9Direct3DFromDxgi(Format));
    if (FAILED(hr))
        return hr;

    FlushDriver();

    Info.cbSize = sizeof(Info);
    if (!GetWindowInfo(Window, &Info))
        return GetLastError() == ERROR_INVALID_WINDOW_HANDLE ? D3DERR_INVALIDCALL : S_OK;

    ZeroMemory(Present, sizeof(*Present));
    Present->hWindow = Window;
    Present->DstRect = *To;
    Present->SrcRect = *From;
    Present->pSrcSubRects = &Present->SrcRect;
    Present->SubRectCnt = 1;
    Present->Flags.Blt = TRUE;
    Present->Flags.SrcRectValid = TRUE;
    Present->Flags.DstRectValid = TRUE;
    Present->Flags.RedirectedBlt = TRUE;
    Present->PresentHistoryToken.Model = D3DKMT_PM_REDIRECTED_BLT;
    Present->PresentHistoryToken.Token.Blt.hPhysicalSurface = reinterpret_cast<ULONG_PTR>(Share);
    Present->PresentHistoryToken.Token.Blt.EventId = UpdateId;

    hr = DriverPresent(Source->DriverResource, WindowSurface != nullptr ? WindowSurface->DriverResource : NULL,
                       Present->Flags.Value & 7);
    FlushDriver();
    if (Lost)
        return D3DERR_DEVICELOST;
    return hr;
}

/* The ordinals dwmapi gives its security descriptor helpers */
static constexpr WORD D9AllocateSecurityOrdinal = 136;
static constexpr WORD D9FreeSecurityOrdinal = 137;

static constexpr UINT D9EarlyNotifyVersion = 0x6000;

static constexpr UINT D9FlexibleRefreshVersion = 0x8000;

static constexpr DWORD D9SemaphoreAccess = SYNCHRONIZE | SEMAPHORE_MODIFY_STATE;
static constexpr LONG D9SemaphoreMaximum = 31;
static constexpr DWORD D9PresentLimitWait = 2000;

const D9CompositionCalls*
D9Composition(VOID)
{
    static D9CompositionCalls Calls;
    static INIT_ONCE Once = INIT_ONCE_STATIC_INIT;
    BOOL Pending = FALSE;
    HMODULE User;
    HMODULE Dwm;
    HMODULE Composition;

    if (!InitOnceBeginInitialize(&Once, 0, &Pending, nullptr) || !Pending)
        return &Calls;

    User = LoadLibraryW(L"win32u.dll");
    Dwm = LoadLibraryW(L"dwmapi.dll");
    Composition = LoadLibraryW(L"dcomp.dll");
    if (User != NULL)
    {
        Calls.Bind = reinterpret_cast<decltype(Calls.Bind)>(GetProcAddress(User, "NtBindCompositionSurface"));
        Calls.Unbind = reinterpret_cast<decltype(Calls.Unbind)>(GetProcAddress(User, "NtUnBindCompositionSurface"));
        Calls.Notify = reinterpret_cast<decltype(Calls.Notify)>(
            GetProcAddress(User, "NtNotifyPresentToCompositionSurface"));
        Calls.QueryStatistics = reinterpret_cast<decltype(Calls.QueryStatistics)>(
            GetProcAddress(User, "NtQueryCompositionSurfaceStatistics"));
    }
    if (Dwm != NULL)
    {
        Calls.AllocateSecurity = reinterpret_cast<decltype(Calls.AllocateSecurity)>(
            GetProcAddress(Dwm, MAKEINTRESOURCEA(D9AllocateSecurityOrdinal)));
        Calls.FreeSecurity = reinterpret_cast<decltype(Calls.FreeSecurity)>(
            GetProcAddress(Dwm, MAKEINTRESOURCEA(D9FreeSecurityOrdinal)));
    }
    if (Composition != NULL)
    {
        Calls.CreateSurfaceHandle = reinterpret_cast<decltype(Calls.CreateSurfaceHandle)>(
            GetProcAddress(Composition, "DCompositionCreateSurfaceHandle"));
    }
    if (Calls.Bind == nullptr || Calls.CreateSurfaceHandle == nullptr || Calls.AllocateSecurity == nullptr)
        D9Trace(L"the compositor entry points for flip model presents are missing");
    InitOnceComplete(&Once, 0, nullptr);
    return &Calls;
}

/* The semaphore starts at the present limit; DWM waits on it too, so it carries DWM's security */
HANDLE
D9Device::AcquireFlipSemaphore(VOID)
{
    const D9CompositionCalls* Calls = D9Composition();
    SECURITY_ATTRIBUTES Attributes = {};
    PSECURITY_DESCRIPTOR Security = nullptr;

    if (FlipSemaphore == NULL)
    {
        FlipSemaphoreId = 1;
        FlipSemaphoreUsers = 0;
        Attributes.nLength = sizeof(Attributes);
        if (Calls->AllocateSecurity != nullptr && SUCCEEDED(Calls->AllocateSecurity(&Security, D9SemaphoreAccess)))
        {
            Attributes.lpSecurityDescriptor = Security;
            FlipSemaphore = CreateSemaphoreExA(&Attributes, static_cast<LONG>(PresentLimit), D9SemaphoreMaximum,
                                               nullptr, 0, D9SemaphoreAccess);
            if (Calls->FreeSecurity != nullptr)
                Calls->FreeSecurity(Security);
        }
        if (FlipSemaphore == NULL)
            D9Trace(L"the flip model present semaphore could not be made");
    }
    FlipSemaphoreUsers += 1;
    return FlipSemaphore;
}

VOID
D9Device::ReleaseFlipSemaphore(VOID)
{
    if (FlipSemaphore == NULL)
        return;

    FlipSemaphoreUsers -= 1;
    if (FlipSemaphoreUsers == 0)
    {
        CloseHandle(FlipSemaphore);
        FlipSemaphore = NULL;
        FlipSemaphoreId = 0;
    }
}

BOOLEAN
D9Device::PresentLimitReached(VOID)
{
    DWORD Wait;

    if (FlipSemaphore == NULL)
        return FALSE;

    Wait = WaitForSingleObject(FlipSemaphore, 0);
    if (Wait == WAIT_TIMEOUT)
        return TRUE;
    if (Wait == WAIT_OBJECT_0)
        ReleaseSemaphore(FlipSemaphore, 1, nullptr);
    return FALSE;
}

VOID
D9Device::ExchangeTargets(
    _Inout_updates_(D9MaxRenderTargets) D9Surface** Targets,
    _Inout_ D9Surface** Depth)
{
    D9Surface* Held;

    for (UINT Index = 0; Index < Caps.NumSimultaneousRTs && Index < D9MaxRenderTargets; Index++)
    {
        AcquireWriteAccess(Targets[Index]);
        Held = RenderTargets[Index];
        RenderTargets[Index] = Targets[Index];
        Targets[Index] = Held;
        TargetsDirty |= 1UL << Index;
    }
    Held = DepthStencil;
    DepthStencil = *Depth;
    *Depth = Held;
    DepthDirty = TRUE;
}

static
VOID
D9FollowPresentLimit(
    _In_ HANDLE Semaphore,
    _Inout_ INT* Change)
{
    if (*Change == 0)
        return;

    if (*Change > 0)
    {
        if (!ReleaseSemaphore(Semaphore, *Change, nullptr))
            D9Trace(L"the flip model present limit could not be raised");
    }
    else
    {
        for (INT Taken = 0; Taken < -*Change; Taken++)
        {
            if (WaitForSingleObject(Semaphore, D9PresentLimitWait) == WAIT_TIMEOUT)
                break;
        }
    }
    *Change = 0;
}

HRESULT
D9Device::PresentToCompositor(
    _In_ D9Resource* Source,
    _In_ const D9ComposedPresent* Composed)
{
    const D9CompositionCalls* Calls = D9Composition();
    D3DKMT_PRESENT* Present = &PendingPresent;
    D3DKMT_FLIPMODEL_PRESENTHISTORYTOKEN* Flip;
    BOOLEAN DoNotWait = (Composed->Flags & D3DPRESENT_DONOTWAIT) != 0;
    BOOLEAN NotifiesEarly = DriverVersion > D9EarlyNotifyVersion;
    const RGNDATA* Dirty = Composed->DirtyRegion;
    D3DDDI_PRESENTFLAGS DriverFlags = {};
    NTSTATUS Status;
    HRESULT hr;

    /* A driver past the early notify interface may still hold the last flip; it goes out before this one */
    if (NotifiesEarly && ReadAcquire(&FlipQueued) != 0)
        FlushDriver();

    ZeroMemory(Present, sizeof(*Present));
    Present->Flags.RedirectedFlip = TRUE;
    Present->Flags.FlipDoNotWait = DoNotWait;
    Present->PresentLimitSemaphore = FlipSemaphore;
    if (FlipSemaphore != NULL)
        D9FollowPresentLimit(FlipSemaphore, &PresentLimitChange);

    /* Drivers that notify early take a count here; for older ones the kernel waits on the semaphore */
    if (NotifiesEarly && FlipSemaphore != NULL)
    {
        if (WaitForSingleObject(FlipSemaphore, DoNotWait ? 0 : D9PresentLimitWait) == WAIT_TIMEOUT && DoNotWait)
        {
            ZeroMemory(Present, sizeof(*Present));
            return D3DERR_WASSTILLDRAWING;
        }
        Present->PresentLimitSemaphore = NULL;
    }

    PresentsMade += 1;
    Present->PresentHistoryToken.Model = D3DKMT_PM_REDIRECTED_FLIP;
    Present->PresentHistoryToken.CompositionBindingId = Composed->BindingId;
    Flip = &Present->PresentHistoryToken.Token.Flip;
    Flip->FenceValue = Composed->FenceValue;
    Flip->hLogicalSurface = reinterpret_cast<ULONG64>(Composed->Surface);
    Flip->SwapChainIndex = Composed->SwapChainIndex;
    Flip->PresentLimitSemaphoreId = FlipSemaphoreId;
    Flip->FlipInterval = static_cast<D3DDDI_FLIPINTERVAL_TYPE>(Composed->FlipInterval);
    Flip->PresentCount = PresentsMade;
    Flip->Rotation = D3DDDI_ROTATION_IDENTITY;
    Flip->hSyncObject = Composed->FenceHandle;

    /* Up to fifteen dirty rectangles pass on, anything else is the whole buffer */
    if ((Composed->Flags & D3DPRESENT_DONOTFLIP) == 0)
    {
        if (Dirty != nullptr && Dirty->rdh.nCount >= 1 && Dirty->rdh.nCount <= _countof(Flip->DirtyRegions.Rects))
        {
            Flip->DirtyRegions.NumRects = Dirty->rdh.nCount;
            CopyMemory(Flip->DirtyRegions.Rects, Dirty->Buffer, Dirty->rdh.nCount * sizeof(RECT));
        }
        else
        {
            Flip->DirtyRegions.NumRects = 1;
            SetRect(&Flip->DirtyRegions.Rects[0], 0, 0, Composed->Width, Composed->Height);
        }
    }
    SetRect(&Flip->SourceRect, 0, 0, Composed->Width, Composed->Height);
    Flip->DestWidth = Composed->Width;
    Flip->DestHeight = Composed->Height;
    SetRect(&Flip->TargetRect, 0, 0, Composed->Width, Composed->Height);
    Flip->Transform[0] = 1.0f;
    Flip->Transform[3] = 1.0f;

    if (NotifiesEarly && Calls->Notify != nullptr)
    {
        Status = Calls->Notify(Composed->Surface, &Present->PresentHistoryToken);
        if (!NT_SUCCESS(Status))
        {
            D9Trace(L"NtNotifyPresentToCompositionSurface failed 0x%08lX", Status);
            if (FlipSemaphore != NULL)
                ReleaseSemaphore(FlipSemaphore, 1, nullptr);
            PresentsMade -= 1;
            ZeroMemory(Present, sizeof(*Present));
            return D9HresultFromStatus(Status);
        }
        Flip->Flags.CompSurfaceNotifiedEarly = TRUE;
    }
    Present->PresentCount = PresentsMade;
    Present->Flags.PresentCountValid = TRUE;

    DriverFlags.Blt = TRUE;
    if (DriverVersion > D9FlexibleRefreshVersion)
        DriverFlags.AllowFlexibleRefresh = Composed->FlipInterval <= 1;
    if (NotifiesEarly)
        InterlockedExchange(&FlipQueued, 1);
    hr = DriverPresent(Source->DriverResource, NULL, DriverFlags.Value);
    if (FAILED(hr))
    {
        PresentsMade -= 1;
        return hr;
    }
    QueryPerformanceCounter(&LastPresentTime);
    if (Lost)
        return D3DERR_DEVICELOST;
    return hr;
}

static constexpr UINT D9SyncTokenWaitVersion = 0x6000;

VOID
D9Device::AcquireWriteAccess(
    _In_opt_ D9Surface* Surface)
{
    if (Surface != nullptr && ImplicitChain != nullptr)
        ImplicitChain->AcquireWriteAccess(Surface);
}

VOID
D9ReleaseTrackedFence(
    _In_ D9TrackedFence* Fence)
{
    D3DKMT_DESTROYSYNCHRONIZATIONOBJECT Destroy = {};

    if (InterlockedDecrement(&Fence->References) != 0)
        return;
    Destroy.hSyncObject = Fence->Handle;
    RxGetKmtThunks()->DestroySynchronizationObject(&Destroy);
    delete Fence;
}

VOID
D9Device::WaitOnFence(
    _In_ D9TrackedFence* Fence,
    _In_ UINT64 Value)
{
    D9SyncPacket Packet = {};
    D3DDDIARG_SYNCTOKEN Token = {};
    UINT64 Handle = 0;

    if (DriverVersion <= D9SyncTokenWaitVersion || DeviceFunctions.pfnAcquireResource == nullptr)
    {
        FlushDriver();
        for (UINT Remaining = KernelContextCount; Remaining > 0; Remaining -= 1)
        {
            D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU Wait = {};

            Wait.hContext = KernelContexts[Remaining - 1];
            Wait.ObjectCount = 1;
            Wait.ObjectHandleArray = &Fence->Handle;
            Wait.MonitoredFenceValueArray = &Value;
            if (!NT_SUCCESS(RxGetKmtThunks()->WaitForSynchronizationObjectFromGpu(&Wait)))
            {
                D9Trace(L"waiting for a flip model fence failed");
                break;
            }
        }
        return;
    }

    Packet.Kind = D9SyncKind::Wait;
    Packet.Fence = Fence->Handle;
    Packet.Value = Value;
    Packet.Tracked = Fence;
    InterlockedIncrement(&Fence->References);
    if (FAILED(AcquireSyncToken(&Packet, &Handle)))
    {
        D9ReleaseTrackedFence(Fence);
        return;
    }
    Token.hSyncToken = reinterpret_cast<HANDLE>(Handle);
    DrainBatch();
    DeviceFunctions.pfnAcquireResource(DriverDevice, &Token);
}

/* The kernel waits on the display the chain shows on; a kernel failure only ever costs the device itself */
STDMETHODIMP
D9Device::WaitForVBlank(
    _In_ UINT Chain)
{
    D9_DEVICE_LOCK();
    D3DKMT_WAITFORVERTICALBLANKEVENT Wait = {};
    const KmtThunks* Kmt = RxGetKmtThunks();
    NTSTATUS Status;

    if (NotReset || !IsEx)
        return D3DERR_INVALIDCALL;
    if (Chain >= GetNumberOfSwapChains())
        return D3DERR_INVALIDCALL;
    if (Lost || Kmt == nullptr || Kmt->WaitForVerticalBlankEvent == nullptr)
        return S_OK;

    Wait.hAdapter = KernelAdapter();
    Wait.hDevice = DeviceHandle;
    Wait.VidPnSourceId = Adapter->SourceId;
    Status = Kmt->WaitForVerticalBlankEvent(&Wait);
    if (Status == STATUS_GRAPHICS_GPU_EXCEPTION_ON_DEVICE || Status == STATUS_DEVICE_REMOVED)
    {
        D9Trace(L"the device was lost waiting for a vertical blank (0x%08lX)", Status);
        Lost = TRUE;
    }
    return S_OK;
}

/* Only devices that present through GDI take the mode, and never inside a scene */
STDMETHODIMP
D9Device::SetDialogBoxMode(
    _In_ BOOL EnableDialogs)
{
    D9_DEVICE_LOCK();

    if (NotReset || InScene || (BehaviorFlags & D3DCREATE_ADAPTERGROUP_DEVICE) != 0)
        return D3DERR_INVALIDCALL;
    return ImplicitChain->SwitchDialogMode(EnableDialogs);
}
