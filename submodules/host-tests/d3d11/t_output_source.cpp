/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The compositor's resized buffers belong to the source its display has now
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <limits.h>
#include <strings.h>
#include "../../../dll/directx/wine/d3d11/native.cpp"

#include <stdio.h>
#include <stdlib.h>

#define NO_SOURCE 0xffff
#define BUFFERS 3

static int Checks, Failures;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

static const LUID RenderAdapter = { 5, 0 }, OtherAdapters[] = { { 6, 0 }, { 5, 1 } };
static const HWND OutputWindow = (HWND)(ULONG_PTR)0x20;

static LUID DisplayAdapter = RenderAdapter;
static UINT DisplaySource;
static LONG DisplayWidth = 3840, DisplayHeight = 2160;
static BOOL DisplayKnown = TRUE;

static UINT Created, CreatedSource[16], CreatesUntilFailure = UINT_MAX, CheckedSource = NO_SOURCE;
static UINT Presents, OverlayPresents, OverlaySource;
static D3DKMT_PRESENT Presented;
static NativeDevice *Device;

static bool
SameAdapter(LUID First, LUID Second)
{
    return First.LowPart == Second.LowPart && First.HighPart == Second.HighPart;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { free(Block); return TRUE; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)(ULONG_PTR)0x10; }
VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section) { }
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { }
VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section) { }
HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL Set, LPCWSTR Name) { return (HANDLE)(ULONG_PTR)0x30; }
BOOL WINAPI CloseHandle(HANDLE Object) { return TRUE; }
DWORD WINAPI WaitForSingleObject(HANDLE Object, DWORD Timeout) { return WAIT_OBJECT_0; }
DWORD WINAPI GetTickCount(VOID) { return 1; }
ULONGLONG WINAPI GetTickCount64(VOID) { return 1; }
DWORD WINAPI GetCurrentThreadId(VOID) { return 1; }
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI WakeAllConditionVariable(PCONDITION_VARIABLE Variable) { }
BOOL WINAPI IsWindow(HWND Window) { return Window == OutputWindow; }
HANDLE WINAPI GetPropW(HWND Window, LPCWSTR Name) { return (HANDLE)(ULONG_PTR)(Window == OutputWindow); }

BOOL WINAPI GetClientRect(HWND Window, LPRECT Rect)
{
    Rect->left = Rect->top = 0;
    Rect->right = DisplayWidth;
    Rect->bottom = DisplayHeight;
    return TRUE;
}

BOOL WINAPI IsIconic(HWND Window) { return FALSE; }
BOOL WINAPI GetWindowRect(HWND Window, LPRECT Rect) { return GetClientRect(Window, Rect); }
BOOL WINAPI ClientToScreen(HWND Window, LPPOINT Point) { return TRUE; }

BOOL WINAPI OffsetRect(LPRECT Rect, int X, int Y)
{
    Rect->left += X;
    Rect->top += Y;
    Rect->right += X;
    Rect->bottom += Y;
    return TRUE;
}

int WINAPI InternalGetWindowText(HWND Window, LPWSTR Text, int Size)
{
    Text[0] = 'D';
    Text[1] = 0;
    return 1;
}

NTSTATUS WINAPI D3DKMTOpenAdapterFromGdiDisplayName(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *Open)
{
    if (!DisplayKnown)
        return STATUS_UNSUCCESSFUL;
    Open->hAdapter = 7;
    Open->AdapterLuid = DisplayAdapter;
    Open->VidPnSourceId = DisplaySource;
    return STATUS_SUCCESS;
}

NTSTATUS WINAPI D3DKMTCloseAdapter(const D3DKMT_CLOSEADAPTER *Close) { return STATUS_SUCCESS; }

NTSTATUS WINAPI D3DKMTCheckVidPnExclusiveOwnership(const D3DKMT_CHECKVIDPNEXCLUSIVEOWNERSHIP *Check)
{
    CheckedSource = Check->VidPnSourceId;
    return STATUS_SUCCESS;
}

NTSTATUS WINAPI D3DKMTPresent(D3DKMT_PRESENT *Present)
{
    ++Presents;
    Presented = *Present;
    return STATUS_SUCCESS;
}

NTSTATUS WINAPI D3DKMTPresentMultiPlaneOverlay(CONST D3DKMT_PRESENT_MULTIPLANE_OVERLAY *Present)
{
    ++OverlayPresents;
    OverlaySource = Present->VidPnSourceId;
    CHECK(Present->PresentPlaneCount == 2);
    return STATUS_SUCCESS;
}

NTSTATUS WINAPI D3DKMTGetDeviceState(D3DKMT_GETDEVICESTATE *State)
{
    State->ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    return STATUS_SUCCESS;
}

NTSTATUS WINAPI D3DKMTWaitForIdle(const D3DKMT_WAITFORIDLE *Wait) { return STATUS_SUCCESS; }

BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER *Counter)
{
    Counter->QuadPart = 1;
    return TRUE;
}

static void *FactoryMethods[64];
static struct { void **Methods; } Factory = { FactoryMethods };

static ULONG WINAPI FactoryReference(void *) { return 1; }

static HRESULT APIENTRY
DriverPresent(DXGI_DDI_ARG_PRESENT *Args)
{
    DXGIDDICB_PRESENT Callback = {};

    Callback.pDXGIContext = Args->pDXGIContext;
    Callback.hSrcAllocation = 9;
    return NativePresent(Device->runtime_device, &Callback);
}

static HRESULT WINAPI
RuntimeAllocation(HANDLE, HANDLE, D3DKMT_HANDLE *Allocation)
{
    *Allocation = 10;
    return S_OK;
}

static HRESULT APIENTRY DriverRotate(DXGI_DDI_ARG_ROTATE_RESOURCE_IDENTITIES *) { return S_OK; }
static SIZE_T APIENTRY DriverResourceSize(D3D10DDI_HDEVICE, const D3D11DDIARG_CREATERESOURCE *) { return 1; }
static VOID APIENTRY DriverDestroy(D3D10DDI_HDEVICE, D3D10DDI_HRESOURCE) { }
static HRESULT WINAPI RuntimeRegister(HANDLE, HANDLE, D3DKMT_CREATEALLOCATIONFLAGS, const void *, UINT) { return S_OK; }
static HRESULT WINAPI RuntimeRotate(HANDLE, const HANDLE *, UINT) { return S_OK; }
static HRESULT WINAPI RuntimeRelease(HANDLE, HANDLE) { return S_OK; }

static VOID APIENTRY
DriverCreate(D3D10DDI_HDEVICE, const D3D11DDIARG_CREATERESOURCE *Args, D3D10DDI_HRESOURCE, D3D10DDI_HRTRESOURCE)
{
    if (CreatesUntilFailure-- == 0)
        Device->operation_error = E_OUTOFMEMORY;
    if (Created < ARRAYSIZE(CreatedSource))
        CreatedSource[Created] = Args->pPrimaryDesc ? Args->pPrimaryDesc->VidPnSourceId : NO_SOURCE;
    ++Created;
}

static void
CheckBuffers(UINT Source)
{
    CHECK(Created == BUFFERS);
    for (UINT i = 0; i < min(Created, BUFFERS); i++)
        CHECK(CreatedSource[i] == Source);
}

static void
CheckPresents(IDXGISwapChain1 *Chain, UINT Source)
{
    NativePresentContext Context = {};
    DXGIDDICB_PRESENT Callback = {};

    if (SameAdapter(DisplayAdapter, RenderAdapter))
    {
        CHECK(Chain->Present(0, DXGI_PRESENT_TEST) == S_OK);
        CHECK(CheckedSource == Source);
    }
    Context.swapchain = static_cast<NativeSwapChain *>(Chain);
    Callback.pDXGIContext = NativeBeginPresent(Device, &Context);
    Callback.hSrcAllocation = 9;
    CHECK(NativePresent(Device->runtime_device, &Callback) == S_OK);
    CHECK(NativeEndPresent(Device, 0));
    CHECK(Presented.VidPnSourceId == Source);
    CHECK(Presented.hSource == 9);
}

static HRESULT WINAPI
RuntimeHandles(HANDLE, HANDLE, D3DKMT_HANDLE *Kernel, D3DKMT_HANDLE *Share)
{
    if (Kernel)
        *Kernel = 11;
    *Share = 12;
    return S_OK;
}

/* Planes that nobody shows have to be refused, so that DWM draws them itself */
static void
CheckOverlays(IDXGISwapChain1 *Chain, UINT Source)
{
    const bool Shown = SameAdapter(DisplayAdapter, RenderAdapter);
    DXGI_PRESENT_PARAMETERS Parameters = {};
    DWM_OVERLAY_PLANE Plane = {};
    const LONG References = Device->references;
    const LONG Children = Device->children;

    Presents = OverlayPresents = 0;
    OverlaySource = NO_SOURCE;
    Plane.Texture = new NativeTexture2D(Device);
    CHECK(Plane.Texture != NULL);
    if (!Plane.Texture) return;
    Plane.Source.right = Plane.Source.bottom = 64;
    Plane.Destination = Plane.Source;
    CHECK(static_cast<NativeSwapChain *>(Chain)->PresentWithOverlays(0, 0, &Parameters, 1, &Plane) ==
          (Shown ? S_OK : DXGI_ERROR_UNSUPPORTED));
    CHECK(OverlayPresents == (Shown ? 1u : 0u));
    CHECK(OverlaySource == (Shown ? Source : NO_SOURCE));
    CHECK(!Presents);
    CHECK(!static_cast<NativeSwapChain *>(Chain)->overlay_count);
    Plane.Texture->Release();
    CHECK(Device->references == References);
    CHECK(Device->children == Children);
}

static HRESULT
Resize(IDXGISwapChain1 *Chain, LUID Adapter, UINT Source, LONG Width, LONG Height)
{
    DisplayAdapter = Adapter;
    DisplaySource = Source;
    DisplayWidth = Width;
    DisplayHeight = Height;
    Created = 0;
    return Chain->ResizeBuffers(0, Width, Height, DXGI_FORMAT_UNKNOWN, 0);
}

int
main(void)
{
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC Fullscreen = {};
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGISwapChain1 *Chain = NULL;

    FactoryMethods[1] = FactoryMethods[2] = (void *)FactoryReference;
    Device = new NativeDevice;
    Device->feature_level = D3D_FEATURE_LEVEL_11_0;
    Device->context = new NativeContext(Device);
    Device->adapter_luid = RenderAdapter;
    Device->software_render = true;
    Device->dxgi_functions.pfnPresent = DriverPresent;
    Device->dxgi_functions.pfnRotateResourceIdentities = DriverRotate;
    Device->rotate_resources = RuntimeRotate;
    Device->functions.pfnCalcPrivateResourceSize = DriverResourceSize;
    Device->functions.pfnCreateResource = DriverCreate;
    Device->functions.pfnDestroyResource = DriverDestroy;
    Device->register_resource = RuntimeRegister;
    Device->get_single_allocation = RuntimeAllocation;
    Device->get_resource_handles = RuntimeHandles;
    Device->release_resource = RuntimeRelease;

    Fullscreen.Windowed = TRUE;
    Desc.Width = DisplayWidth;
    Desc.Height = DisplayHeight;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_BACK_BUFFER;
    Desc.BufferCount = BUFFERS;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    DisplaySource = 1;
    CHECK(Device->create_swapchain((IDXGIFactory *)&Factory, OutputWindow, &Desc, &Fullscreen, NULL, &Chain) == S_OK);
    if (Chain == NULL)
    {
        printf("%d checks, %d failures\n", Checks, Failures);
        return 1;
    }
    CheckBuffers(1);
    CheckPresents(Chain, 1);
    CheckOverlays(Chain, 1);

    /* The other monitor goes, comes back, and then this one goes. */
    CHECK(Resize(Chain, RenderAdapter, 0, 3840, 2160) == S_OK);
    CheckBuffers(0);
    CheckPresents(Chain, 0);
    CheckOverlays(Chain, 0);
    CHECK(Resize(Chain, RenderAdapter, 1, 3840, 2160) == S_OK);
    CheckBuffers(1);
    CheckPresents(Chain, 1);
    CheckOverlays(Chain, 1);
    CHECK(Resize(Chain, RenderAdapter, 0, 1024, 600) == S_OK);
    CheckBuffers(0);
    CheckPresents(Chain, 0);
    CheckOverlays(Chain, 0);

    for (LUID OtherAdapter : OtherAdapters)
    {
        /* The source of another adapter's display is no source of this one. */
        CHECK(Resize(Chain, OtherAdapter, 2, 1920, 1080) == S_OK);
        CheckBuffers(NO_SOURCE);
        CheckPresents(Chain, 2);
        CheckOverlays(Chain, 2);
        CHECK(Presented.Flags.RestrictVidPnSource);

        /* A failed way back leaves the output on the other adapter. */
        CreatesUntilFailure = 1;
        CHECK(Resize(Chain, RenderAdapter, 0, 1024, 600) == E_OUTOFMEMORY);
        CHECK(Created == 2);
        CreatesUntilFailure = UINT_MAX;
        Device->operation_error = S_OK;
        DisplayAdapter = OtherAdapter;
        DisplaySource = 2;
        DisplayWidth = 1920;
        DisplayHeight = 1080;
        CHECK(SameAdapter(static_cast<NativeSwapChain *>(Chain)->primary_adapter_luid, OtherAdapter));
        CHECK(static_cast<NativeSwapChain *>(Chain)->cross_adapter_primary);
        CheckPresents(Chain, 2);
        CheckOverlays(Chain, 2);
        CHECK(Presented.Flags.RestrictVidPnSource);

        CHECK(Resize(Chain, RenderAdapter, 1, 3840, 2160) == S_OK);
        CheckBuffers(1);
        CheckPresents(Chain, 1);
        CheckOverlays(Chain, 1);
        CHECK(!Presented.Flags.RestrictVidPnSource);
    }

    /* A failed resize keeps the old buffers, and with them their source. */
    CreatesUntilFailure = 1;
    CHECK(Resize(Chain, RenderAdapter, 0, 1024, 600) == E_OUTOFMEMORY);
    CreatesUntilFailure = UINT_MAX;
    Device->operation_error = S_OK;
    DisplayWidth = 3840;
    DisplayHeight = 2160;
    CheckPresents(Chain, 1);
    CheckOverlays(Chain, 1);

    /* Without an answer the output stays where it was. */
    DisplayKnown = FALSE;
    CHECK(Resize(Chain, RenderAdapter, 0, 3840, 2160) == S_OK);
    CheckBuffers(1);
    CheckPresents(Chain, 1);
    CheckOverlays(Chain, 1);

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
