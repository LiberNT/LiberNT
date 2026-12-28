/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared flip buffers, driver refusals and whole-chain fallback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_5.h>
#include <d3dkmthk.h>
#include <d3d12umddi.h>
#include <stdio.h>
#include "dll/directx/wine/dxgi/flip_display.h"
#include "dll/directx/wine/d3d11/native_display.h"
#include "drivers/directx/dxgkrnl/fliprequest.h"
#include "dll/directx/wine/d3d12/native12_display.h"

static UINT Checks, Failures;
#define CHECK(Test) do { ++Checks; if (!(Test)) { ++Failures; printf("FAIL %d: %s\n", __LINE__, #Test); } } while (0)

static DXGI_SWAP_CHAIN_DESC1 Chain;
static D3DKMT_CURRENTDISPLAYMODE Current;

enum RESPONSE { Accept, Refuse, NotPrimary, FailBoth };

static void TestDriver(BOOL Twelve, enum RESPONSE Reply)
{
    BOOL Display = NativeFlipCandidate(&Chain);
    UINT Calls = 0;
    HRESULT Result;
    do
    {
        BOOL Primary;
        ++Calls;
        CHECK(Display == (Calls == 1));
        if (Twelve)
        {
            D3D12_HEAP_FLAGS Flags = Native12FlipHeap(Display);
            CHECK(Flags & D3D12_HEAP_FLAG_SHARED);
            CHECK(!!(Flags & D3D12_HEAP_FLAG_ALLOW_DISPLAY) == (Calls == 1));
            CHECK(!!(Native12HeapFlags(D3D12DDI_HEAP_FLAG_RT_DS_TEXTURES, Flags) & D3D12DDI_HEAP_FLAG_PRIMARY) == (Calls == 1));
            CHECK(!!(Native12Optimization(D3D12DDI_RESOURCE_OPTIMIZATION_FLAG_SHADER_RESOURCE, Flags) & D3D12DDI_RESOURCE_OPTIMIZATION_FLAG_PRIMARY) == (Calls == 1));
            Primary = Native12PrimaryAllocation(1, Reply != NotPrimary);
        }
        else
        {
            DXGI_DDI_PRIMARY_DESC Mode = {0};
            D3D11DDIARG_CREATERESOURCE Args = {0};
            Args.BindFlags = D3D10_DDI_BIND_RENDER_TARGET;
            Args.Format = Chain.Format;
            if (Display)
            {
                CHECK(NativeOptionalPrimary(&Mode, &Current.DisplayMode, Chain.Format));
                CHECK(Mode.ModeDesc.Format == Args.Format);
            }
            CHECK(NativePresentBindings(&Args, TRUE, Display ? &Mode : NULL, TRUE));
            CHECK(Args.BindFlags & D3D10_DDI_BIND_RENDER_TARGET);
            CHECK(Args.BindFlags & D3D10_DDI_BIND_PRESENT);
            CHECK(Args.BindFlags & D3D10_DDI_BIND_SHADER_RESOURCE);
            CHECK(Args.MiscFlags & D3D10_DDI_RESOURCE_MISC_SHARED);
            CHECK(!!(Args.MiscFlags & D3DWDDM2_0DDI_RESOURCE_MISC_DISPLAYABLE_SURFACE) == (Calls == 1));
            CHECK((Args.pPrimaryDesc != NULL) == (Calls == 1));
            if (Args.pPrimaryDesc && Reply == NotPrimary)
                Args.pPrimaryDesc->DriverFlags = DXGI_DDI_PRIMARY_DRIVER_FLAG_NO_SCANOUT;
            Primary = NativeCanScanOut(&Mode, 5, 6);
        }
        Result = Reply == FailBoth || (Reply == Refuse && Display) ? E_FAIL : S_OK;
        if (Calls > 2) break;
        if (!NativeFlipRetry(&Display, Result, Primary)) break;
    } while (TRUE);
    CHECK(Calls == (Reply == Accept ? 1 : 2));
    CHECK(Display == (Reply == Accept));
    CHECK(FAILED(Result) == (Reply == FailBoth));
}

static void TestMode(void)
{
    D3DKMT_DISPLAYMODE Mode = {0};
    DXGI_DDI_PRIMARY_DESC Primary = {0};
    Mode.Width = 2560;
    Mode.Height = 1440;
    Mode.RefreshRate.Numerator = 60000;
    Mode.RefreshRate.Denominator = 1001;
    Mode.ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
    Mode.DisplayOrientation = D3DDDI_ROTATION_IDENTITY;
    Mode.Format = D3DDDIFMT_X8R8G8B8;
    CHECK(NativeOptionalPrimary(&Primary, &Mode, DXGI_FORMAT_B8G8R8A8_UNORM));
    CHECK(Primary.Flags == DXGI_DDI_PRIMARY_OPTIONAL && !Primary.DriverFlags && !Primary.VidPnSourceId);
    CHECK(Primary.ModeDesc.Width == 2560 && Primary.ModeDesc.Height == 1440);
    CHECK(Primary.ModeDesc.RefreshRate.Numerator == 60000 && Primary.ModeDesc.RefreshRate.Denominator == 1001);
    CHECK(Primary.ModeDesc.Format == DXGI_FORMAT_B8G8R8A8_UNORM);
    CHECK(Primary.ModeDesc.Rotation == DXGI_DDI_MODE_ROTATION_IDENTITY);
    Mode.DisplayOrientation = D3DDDI_ROTATION_90;
    CHECK(!NativeOptionalPrimary(&Primary, &Mode, DXGI_FORMAT_B8G8R8A8_UNORM));
    Mode.DisplayOrientation = D3DDDI_ROTATION_IDENTITY;
    Mode.Format = D3DDDIFMT_UNKNOWN;
    CHECK(!NativeOptionalPrimary(&Primary, &Mode, DXGI_FORMAT_B8G8R8A8_UNORM));
    CHECK(!NativeCanScanOut(&Primary, 0, 1));
    CHECK(!NativeCanScanOut(&Primary, 1, 0));
    CHECK(NativeCanScanOut(&Primary, 1, 2));
    Primary.DriverFlags = DXGI_DDI_PRIMARY_DRIVER_FLAG_NO_SCANOUT;
    CHECK(!NativeCanScanOut(&Primary, 1, 2));
}

static PSRWLOCK Held;

void WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock)
{
    CHECK(!Held);
    Held = Lock;
}

void WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock)
{
    CHECK(Held == Lock);
    Held = NULL;
}

static void TestAllocations(void)
{
    NATIVE12_DISPLAY_LIST List = {0};
    NATIVE12_DISPLAY_REQUEST A, B;
    D3DDDI_ALLOCATIONINFO2 Info = {0};
    Info.hAllocation = 5;
    Info.Flags.Primary = 1;
    Native12BeginDisplay(&List, &A, &A, 1);
    Native12BeginDisplay(&List, &B, &B, 2);
    Native12RecordDisplay(&List, &Info, 1, &Info);
    CHECK(!A.Received && !B.Received);
    Native12RecordDisplay(&List, &A, 1, &Info);
    CHECK(A.Received && !B.Received);
    CHECK(Native12EndDisplay(&List, &A));
    CHECK(A.Primary == Info.hAllocation);
    CHECK(List.Head == &B && !B.Next);
    Info.Flags.Stereo = 1;
    Native12RecordDisplay(&List, &B, 1, &Info);
    CHECK(!Native12EndDisplay(&List, &B));
    Info.Flags.Stereo = 0;
    Native12BeginDisplay(&List, &A, &A, 1);
    Native12RecordDisplay(&List, &A, 2, &Info);
    CHECK(!Native12EndDisplay(&List, &A));
    Info.VidPnSourceId = 1;
    Native12BeginDisplay(&List, &A, &A, 1);
    Native12RecordDisplay(&List, &A, 1, &Info);
    CHECK(Native12EndDisplay(&List, &A) == Info.hAllocation);
    Info.VidPnSourceId = 0;
    Native12BeginDisplay(&List, &A, &A, 1);
    Native12RecordDisplay(&List, &A, 1, &Info);
    Native12RecordDisplay(&List, &A, 1, &Info);
    CHECK(!Native12EndDisplay(&List, &A));
    Native12BeginDisplay(&List, &A, &A, 1);
    CHECK(!Native12EndDisplay(&List, &A));
    Native12BeginDisplay(&List, &A, &A, 1);
    Info.hAllocation = 0;
    Native12RecordDisplay(&List, &A, 1, &Info);
    CHECK(!Native12EndDisplay(&List, &A));
    CHECK(!List.Head && !Held);
}

/* A driver that names no screen gets the one the buffer is asked for; one that names a screen keeps it */
static void TestScreens(void)
{
    NATIVE12_DISPLAY_LIST List = {0};
    NATIVE12_DISPLAY_REQUEST A, B;
    D3DDDI_ALLOCATIONINFO2 Info[3] = {{0}};
    Info[0].Flags.Primary = Info[1].Flags.Primary = 1;
    Info[0].VidPnSourceId = Info[2].VidPnSourceId = D3DDDI_ID_UNINITIALIZED;
    Info[1].VidPnSourceId = 3;
    Native12BeginDisplay(&List, &A, &A, 1);
    Native12BeginDisplay(&List, &B, &B, 2);
    Native12NameDisplay(&List, &List, ARRAYSIZE(Info), Info);
    CHECK(Info[0].VidPnSourceId == D3DDDI_ID_UNINITIALIZED);
    Native12NameDisplay(&List, &A, ARRAYSIZE(Info), Info);
    CHECK(Info[0].VidPnSourceId == 1);
    CHECK(Info[1].VidPnSourceId == 3);
    CHECK(Info[2].VidPnSourceId == D3DDDI_ID_UNINITIALIZED);
    Info[0].VidPnSourceId = D3DDDI_ID_UNINITIALIZED;
    Native12NameDisplay(&List, &B, 1, Info);
    CHECK(Info[0].VidPnSourceId == 2);
    Native12NameDisplay(&List, &B, 0, NULL);
    Native12EndDisplay(&List, &A);
    Native12EndDisplay(&List, &B);
    CHECK(!List.Head && !Held);
}

static RECT Bounds = {0, 0, 1920, 1080};
static RECT Client, Frame;
static D3DKMT_ADAPTERTYPE Type;
static UINT Source, Opens, Closes, RejectQuery;
static BOOL Mpo;
static LONG Style, Extended;
static LUID Adapter = {4, 2};

HMONITOR WINAPI MonitorFromWindow(HWND Window, DWORD Flags)
{
    CHECK(Window == (HWND)3 && Flags == MONITOR_DEFAULTTOPRIMARY);
    return (HMONITOR)4;
}

BOOL WINAPI GetMonitorInfoW(HMONITOR Monitor, LPMONITORINFO Info)
{
    CHECK(Monitor == (HMONITOR)4 && Info->cbSize == sizeof(MONITORINFOEXW));
    Info->rcMonitor = Bounds;
    ((MONITORINFOEXW *)Info)->szDevice[0] = 'D';
    return TRUE;
}

BOOL WINAPI GetClientRect(HWND Window, LPRECT Rect)
{
    CHECK(Window == (HWND)3);
    *Rect = Client;
    return TRUE;
}

BOOL WINAPI GetWindowRect(HWND Window, LPRECT Rect)
{
    CHECK(Window == (HWND)3);
    *Rect = Frame;
    return TRUE;
}

LONG WINAPI GetWindowLongW(HWND Window, int Index)
{
    CHECK(Window == (HWND)3);
    return Index == GWL_STYLE ? Style : Extended;
}

NTSTATUS APIENTRY D3DKMTOpenAdapterFromGdiDisplayName(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *Open)
{
    CHECK(Open->DeviceName[0] == 'D');
    ++Opens;
    Open->hAdapter = 7;
    Open->AdapterLuid = Adapter;
    Open->VidPnSourceId = Source;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY D3DKMTCloseAdapter(const D3DKMT_CLOSEADAPTER *Close)
{
    CHECK(Close->hAdapter == 7);
    ++Closes;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY D3DKMTQueryAdapterInfo(const D3DKMT_QUERYADAPTERINFO *Query)
{
    CHECK(Query->hAdapter == 7);
    if (RejectQuery == Query->Type) return STATUS_NOT_SUPPORTED;
    if (Query->Type == KMTQAITYPE_ADAPTERTYPE)
    {
        CHECK(Query->PrivateDriverDataSize == sizeof(Type));
        *(D3DKMT_ADAPTERTYPE *)Query->pPrivateDriverData = Type;
    }
    else if (Query->Type == KMTQAITYPE_MULTIPLANEOVERLAY_SUPPORT)
    {
        CHECK(Query->PrivateDriverDataSize == sizeof(D3DKMT_MULTIPLANEOVERLAY_SUPPORT));
        ((D3DKMT_MULTIPLANEOVERLAY_SUPPORT *)Query->pPrivateDriverData)->Supported = Mpo;
    }
    else
    {
        CHECK(Query->Type == KMTQAITYPE_CURRENTDISPLAYMODE && Query->PrivateDriverDataSize == sizeof(Current));
        CHECK(((D3DKMT_CURRENTDISPLAYMODE *)Query->pPrivateDriverData)->VidPnSourceId == Source);
        *(D3DKMT_CURRENTDISPLAYMODE *)Query->pPrivateDriverData = Current;
    }
    return STATUS_SUCCESS;
}

static void Output(BOOL Expected)
{
    BOOL Foreign = FALSE;
    LUID Local = {4, 2};
    D3DKMT_CURRENTDISPLAYMODE Mode = {0};
    CHECK(NativeFlipOutput((HWND)3, &Local, &Foreign, &Chain, &Mode) == Expected);
    CHECK(Foreign == (Adapter.HighPart != Local.HighPart));
    CHECK(Opens == Closes);
}

static void TestOutput(void)
{
    D3DKMT_DISPLAYMODE *Mode = &Current.DisplayMode;
    Frame = Client = Bounds;
    Style = WS_POPUP | WS_VISIBLE;
    Type.RenderSupported = Type.DisplaySupported = TRUE;
    Mode->Width = Chain.Width;
    Mode->Height = Chain.Height;
    Mode->DisplayOrientation = D3DDDI_ROTATION_IDENTITY;
    Mode->ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
    Mode->RefreshRate.Numerator = 60;
    Mode->RefreshRate.Denominator = 1;
    Mpo = FALSE;
    Mode->Format = Chain.Format == DXGI_FORMAT_B8G8R8A8_UNORM ? D3DDDIFMT_X8R8G8B8 :
                   Chain.Format == DXGI_FORMAT_R8G8B8A8_UNORM ? D3DDDIFMT_A8B8G8R8 : D3DDDIFMT_A2B10G10R10;
    Output(TRUE);
    ++Frame.left;
    --Client.bottom;
    Style = WS_OVERLAPPEDWINDOW;
    Output(TRUE);
    Style = WS_POPUP | WS_VISIBLE;
    --Frame.left;
    ++Client.bottom;
    --Bounds.right;
    Output(FALSE);
    ++Bounds.right;
    Style |= WS_CHILD;
    Output(FALSE);
    Style &= ~WS_CHILD;
    ++Adapter.HighPart;
    Output(FALSE);
    --Adapter.HighPart;
    Source = 1;
    Output(FALSE);
    Current.VidPnSourceId = 1;
    Output(TRUE);
    Current.VidPnSourceId = 0;
    Source = 0;
    Type.IndirectDisplayDevice = TRUE;
    Output(FALSE);
    Type.IndirectDisplayDevice = FALSE;
    Type.SoftwareDevice = TRUE;
    Output(FALSE);
    Type.SoftwareDevice = FALSE;
    Type.RenderSupported = FALSE;
    Output(FALSE);
    Type.RenderSupported = TRUE;
    Type.DisplaySupported = FALSE;
    Output(FALSE);
    Type.DisplaySupported = TRUE;
    RejectQuery = KMTQAITYPE_ADAPTERTYPE;
    Output(FALSE);
    RejectQuery = KMTQAITYPE_CURRENTDISPLAYMODE;
    Output(FALSE);
    RejectQuery = 0;
    Current.VidPnSourceId = 1;
    Output(FALSE);
    Current.VidPnSourceId = 0;
    Mode->RefreshRate.Denominator = 0;
    Output(FALSE);
    Mode->RefreshRate.Denominator = 1;
    Mode->Width--;
    Output(FALSE);
    Mode->Width++;
    Mode->DisplayOrientation = D3DDDI_ROTATION_180;
    Output(FALSE);
    Mode->DisplayOrientation = D3DDDI_ROTATION_IDENTITY;
    Mode->ScanLineOrdering = D3DDDI_VSSLO_INTERLACED_UPPERFIELDFIRST;
    Output(FALSE);
    Mode->ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
    Mode->Format = Chain.Format == DXGI_FORMAT_B8G8R8A8_UNORM ? D3DDDIFMT_X8B8G8R8 : D3DDDIFMT_X8R8G8B8;
    Output(FALSE);
    Mpo = TRUE;
    RejectQuery = KMTQAITYPE_MULTIPLANEOVERLAY_SUPPORT;
    Output(FALSE);
    RejectQuery = 0;
    Output(TRUE);
    DXGI_DDI_PRIMARY_DESC Primary = {0};
    CHECK(NativeOptionalPrimary(&Primary, Mode, Chain.Format));
    CHECK(Primary.ModeDesc.Format == Chain.Format);
    CHECK(Primary.ModeDesc.Width == Chain.Width && Primary.ModeDesc.Height == Chain.Height);
    CHECK(!NativeOptionalPrimary(&Primary, Mode, DXGI_FORMAT_R16G16B16A16_FLOAT));
    Mode->Format = D3DDDIFMT_UNKNOWN;
    Output(FALSE);
    Mode->Format = D3DDDIFMT_R5G6B5;
    Output(FALSE);
    Mode->Format = D3DDDIFMT_X8R8G8B8;
    Chain.Flags = DXGI_SWAP_CHAIN_FLAG_GDI_COMPATIBLE;
    CHECK(!NativeFlipCandidate(&Chain));
    Chain.Flags = DXGI_SWAP_CHAIN_FLAG_HW_PROTECTED;
    CHECK(!NativeFlipCandidate(&Chain));
    Chain.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    CHECK(NativeFlipCandidate(&Chain));
    Chain.Flags = 0;
}

static void TestRetrySet(BOOL Twelve)
{
    const UINT Count = Chain.BufferCount + (Twelve ? 3 : 0);
    for (UINT Bad = 0; Bad < Count; ++Bad)
    {
        BOOL Display = TRUE;
        UINT Requests = 0, Ordinary = 0;
        for (UINT i = 0; i < Count;)
        {
            BOOL Shared = i != Bad;
            if (Display) ++Requests;
            else ++Ordinary;
            if (NativeFlipRetry(&Display, S_OK, Shared))
            {
                CHECK(i == Bad && !Display);
                i = 0;
                continue;
            }
            ++i;
        }
        CHECK(Requests == Bad + 1 && Ordinary == Count);
        CHECK(!NativeFlipRetry(&Display, E_FAIL, FALSE));
    }
    D3D12DDI_RESOURCE_OPTIMIZATION_FLAGS Shader = D3D12DDI_RESOURCE_OPTIMIZATION_FLAG_SHADER_RESOURCE;
    CHECK(Native12Optimization(Shader, Native12FlipHeap(TRUE)) == (Shader | D3D12DDI_RESOURCE_OPTIMIZATION_FLAG_PRIMARY));
    CHECK(Native12Optimization(Shader, Native12FlipHeap(FALSE)) == Shader);
    D3D11DDIARG_CREATERESOURCE Args = {0};
    DXGI_DDI_PRIMARY_DESC Required = {0};
    CHECK(!NativePresentBindings(&Args, TRUE, &Required, TRUE));
    CHECK(Args.BindFlags == D3D10_DDI_BIND_PRESENT);
    CHECK(!(Args.MiscFlags & D3D10_DDI_RESOURCE_MISC_SHARED));
    Args.BindFlags = D3D10_DDI_BIND_RENDER_TARGET;
    Args.MapFlags = 0;
    Args.MiscFlags = 0;
    Required.Flags = DXGI_DDI_PRIMARY_OPTIONAL;
    CHECK(NativePresentBindings(&Args, TRUE, &Required, FALSE));
    CHECK(Args.MiscFlags == D3D10_DDI_RESOURCE_MISC_SHARED && !Args.MapFlags);
    CHECK(Args.BindFlags == (D3D10_DDI_BIND_RENDER_TARGET | D3D10_DDI_BIND_SHADER_RESOURCE | D3D10_DDI_BIND_PRESENT));
}

static void TestPublication(void)
{
    static const UINT Intervals[] = {1, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4};
    RXGK_FLIP_REQUEST Request = {0};
    RXGK_PRIMARY_FRAME *Frame = &Request.Frame;
    D3DKMT_PRESENT Invalid = {0};

    Request.Window = 123;
    Frame->Set.Count = 3;
    Frame->Set.Device = 7;
    for (UINT i = 0; i < Frame->Set.Count; ++i)
        Frame->Set.Allocations[i] = 100 + i;
    for (UINT i = 0; i < ARRAYSIZE(Intervals); ++i)
    {
        D3DKMT_PRESENT Present = {0};
        NTSTATUS Status;
        Frame->Slot = i % Frame->Set.Count;
        Frame->Context = i % 2 ? 0 : 11;
        Frame->Interval = Intervals[i];
        Frame->Released = 40 + Frame->Slot;
        Status = DxgkpBuildIndependentPresent(&Request, &Present);
        CHECK(Frame->Released == 40 + Frame->Slot);
        CHECK(Frame->Set.Count == 3 && Frame->Interval == Intervals[i]);
        {
            CHECK(Status == STATUS_SUCCESS);
            CHECK(Present.FlipInterval == (Intervals[i] ? Intervals[i] : 1));
            CHECK(Present.Flags.Flip && Present.Flags.RestrictVidPnSource);
            CHECK(Present.hSource == 100 + i % 3 && (ULONG_PTR)Present.hWindow == Request.Window);
            CHECK(Present.hDevice == (Frame->Context ? Frame->Context : Frame->Set.Device));
        }
    }
    Frame->Interval = 5;
    CHECK(DxgkpBuildIndependentPresent(&Request, &Invalid) == STATUS_INVALID_PARAMETER);
    Frame->Interval = 0;
    Frame->Slot = Frame->Set.Count;
    CHECK(DxgkpBuildIndependentPresent(&Request, &Invalid) == STATUS_INVALID_PARAMETER);
    Frame->Slot = 0;
    Frame->Released = 0;
    CHECK(DxgkpBuildIndependentPresent(&Request, &Invalid) == STATUS_INVALID_PARAMETER);
}

int main(void)
{
    TestPublication();
    TestAllocations();
    TestScreens();
    TestMode();
    Chain.BufferCount = 3;
    Chain.Width = 1920;
    Chain.Height = 1080;
    Chain.SampleDesc.Count = 1;
    Chain.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Chain.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    const DXGI_FORMAT Formats[] = {DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM};
    for (UINT i = 0; i < ARRAYSIZE(Formats); ++i)
    {
        Chain.Format = Formats[i];
        CHECK(NativeFlipCandidate(&Chain));
        TestOutput();
        for (UINT Twelve = 0; Twelve <= 1; ++Twelve)
        {
            TestRetrySet(Twelve);
            for (int Reply = Accept; Reply <= FailBoth; ++Reply)
                TestDriver(Twelve, Reply);
        }
        Chain.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    }
    CHECK(!Native12PrimaryAllocation(2, TRUE));
    CHECK(Native12PrimaryAllocation(1, TRUE));
    CHECK(!Native12PrimaryAllocation(1, FALSE));
    Chain.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    CHECK(!NativeFlipCandidate(&Chain));
    Chain.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Chain.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    CHECK(!NativeFlipCandidate(&Chain));
    Chain.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    Chain.SampleDesc.Count = 2;
    CHECK(!NativeFlipCandidate(&Chain));
    Chain.SampleDesc.Count = 1;
    Chain.SampleDesc.Quality = 1;
    CHECK(!NativeFlipCandidate(&Chain));
    Chain.SampleDesc.Quality = 0;
    Chain.Stereo = TRUE;
    CHECK(!NativeFlipCandidate(&Chain));
    Chain.Stereo = FALSE;
    Chain.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    CHECK(!NativeFlipCandidate(&Chain));
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
