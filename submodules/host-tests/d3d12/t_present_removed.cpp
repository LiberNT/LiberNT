/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Present tells a program that its device was reset or removed, and queues no frame for it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <limits.h>
#include <math.h>
#include <strings.h>
#include "../../../dll/directx/wine/d3d12/native12_swapchain.cpp"

#include <stdio.h>
#include <stdlib.h>

#define DEVICE 0x40000280u

static int Checks, Failures;
static UINT Queries, Reservations, Signals;
static NTSTATUS Answer;
static D3DKMT_DEVICEEXECUTION_STATE State;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

NTSTATUS APIENTRY D3DKMTGetDeviceState(D3DKMT_GETDEVICESTATE *Query)
{
    ++Queries;
    CHECK(Query->hDevice == DEVICE);
    CHECK(Query->StateType == D3DKMT_DEVICESTATE_EXECUTION);
    if (Answer < 0)
        return Answer;
    Query->ExecutionState = State;
    return STATUS_SUCCESS;
}

DWORD_PTR NTAPI NtUserCallOneParam(DWORD_PTR Param, DWORD Routine)
{
    const DWM_DX_SURFACE_EXCHANGE *Exchange = (const DWM_DX_SURFACE_EXCHANGE *)Param;

    ++Reservations;
    CHECK(Routine == DWM_ROUTINE_DXSURFACE);
    CHECK(Exchange->StructSize == sizeof(*Exchange) && Exchange->Action == DWM_DX_SURFACE_RESERVE);
    return STATUS_SUCCESS;
}

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI AcquireSRWLockShared(PSRWLOCK Lock) { }
VOID WINAPI ReleaseSRWLockShared(PSRWLOCK Lock) { }
DWORD WINAPI GetTickCount(VOID) { return 1; }
BOOL WINAPI SetEvent(HANDLE Event) { return TRUE; }
BOOL WINAPI ResetEvent(HANDLE Event) { return TRUE; }
HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL Set, LPCWSTR Name) { return (HANDLE)(ULONG_PTR)0x20; }
BOOL WINAPI QueryPerformanceFrequency(LARGE_INTEGER *Value) { Value->QuadPart = 10000000; return TRUE; }
BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER *Value) { Value->QuadPart = 555; return TRUE; }
extern "C" int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                           const char *Function, const int Line, const char *Format, ...) { return 0; }

HRESULT STDMETHODCALLTYPE Native12CommandQueue::Signal(ID3D12Fence *Fence, UINT64 Value) { ++Signals; return S_OK; }
HRESULT STDMETHODCALLTYPE Native12CommandQueue::Wait(ID3D12Fence *Fence, UINT64 Value) { return S_OK; }

class FakeFence final : public ID3D12Fence
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **) override { return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT *, void *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetName(const WCHAR *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID, void **) override { return E_NOTIMPL; }
    UINT64 STDMETHODCALLTYPE GetCompletedValue() override { return ~0ull; }
    HRESULT STDMETHODCALLTYPE SetEventOnCompletion(UINT64, HANDLE) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Signal(UINT64) override { return S_OK; }
};

static void
TestLoss(NTSTATUS Status, D3DKMT_DEVICEEXECUTION_STATE Lost)
{
    Native12Device *Device = static_cast<Native12Device *>(calloc(1, sizeof(*Device)));
    Native12CommandQueue *Queue = static_cast<Native12CommandQueue *>(calloc(1, sizeof(*Queue)));
    Native12SwapChain *Chain = static_cast<Native12SwapChain *>(calloc(1, sizeof(*Chain)));
    FakeFence Fence;

    Device->km_device = DEVICE;
    Queue->device = Device;
    Chain->device = Device;
    Chain->queue = Queue;
    Chain->desc.Width = Chain->desc.Height = 64;
    Chain->desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    Chain->desc.BufferCount = 2;
    Chain->desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    Chain->fullscreen_desc.Windowed = TRUE;
    Chain->worker = Chain->worker_wake = Chain->worker_space = Chain->worker_idle = (HANDLE)(ULONG_PTR)0x30;
    Chain->copy_fence = &Fence;
    Chain->release_fences[0] = Chain->release_fences[1] = &Fence;

    Answer = STATUS_SUCCESS;
    State = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Signals = Reservations = 0;
    CHECK(Chain->Present1(1, 0, NULL) == S_OK);
    CHECK(Chain->record_count == 1 && Chain->present_count == 1 && Chain->current == 1 && Signals == 1);
    CHECK(Chain->surface_reserved == 1 && Reservations == 1);

    Answer = Status;
    State = Lost;
    CHECK(Chain->Present1(1, DXGI_PRESENT_TEST, NULL) == S_OK);
    CHECK(Chain->Present1(1, 0, NULL) == DXGI_ERROR_DEVICE_REMOVED);
    CHECK(Chain->record_count == 1 && Chain->present_count == 1 && Chain->current == 1 && Signals == 1);
    CHECK(Chain->surface_reserved == 1 && Reservations == 1);
    CHECK(Device->removed_reason == DXGI_ERROR_DEVICE_REMOVED);

    Queries = 0;
    CHECK(Chain->Present1(1, 0, NULL) == DXGI_ERROR_DEVICE_REMOVED);
    CHECK(Chain->record_count == 1 && Queries == 0);

    free(Chain);
    free(Queue);
    free(Device);
}

int
main(void)
{
    TestLoss(STATUS_SUCCESS, D3DKMT_DEVICEEXECUTION_RESET);
    TestLoss(STATUS_SUCCESS, D3DKMT_DEVICEEXECUTION_HUNG);
    TestLoss(STATUS_SUCCESS, D3DKMT_DEVICEEXECUTION_STOPPED);
    TestLoss(STATUS_DEVICE_REMOVED, D3DKMT_DEVICEEXECUTION_ACTIVE);

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
