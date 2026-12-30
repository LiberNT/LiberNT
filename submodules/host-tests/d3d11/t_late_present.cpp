/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A driver may answer a present late, from another thread, twice or never
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <limits.h>
#include <strings.h>
#include "../../../dll/directx/wine/d3d11/native.cpp"

#include <stdio.h>
#include <stdlib.h>

#define BUFFERS 3
#define PRODUCER_CONTEXT 77
#define CALLER 1
#define WORKER 2

static int Checks, Failures;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

enum ANSWER { ANSWER_AT_ONCE, ANSWER_AT_ONCE_FROM_WORKER, ANSWER_IN_WAIT, ANSWER_NEVER };

static const HWND OutputWindow = (HWND)(ULONG_PTR)0x20, ClientWindow = (HWND)(ULONG_PTR)0x21;
static const HANDLE RuntimeDevice = (HANDLE)(ULONG_PTR)0x50;
static NativeDevice *Device;
static ANSWER Answer;
static DXGIDDICB_PRESENT Asked;
static UINT DriverPresents, Presents, Waits, Locked;
static D3DKMT_PRESENT Presented;
static NTSTATUS PresentStatus;
static HRESULT LateResult;
static UINT Signals, Published;
static bool Retired = true;
static HANDLE Signalled;
static bool Dangling, InDriver, OldAnswers;
static DXGIDDICB_PRESENT Old;
static DWORD Thread = CALLER;
static ULONGLONG Time;
static const char *CallerStack;

extern "C" int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                           const char *Function, const int Line, const char *Format, ...) { return 0; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { free(Block); return TRUE; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)(ULONG_PTR)0x10; }
VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section) { }
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { }
VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section) { }
HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL Set, LPCWSTR Name) { return (HANDLE)(ULONG_PTR)0x30; }
BOOL WINAPI CloseHandle(HANDLE Object) { return TRUE; }
HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES, SIZE_T, LPTHREAD_START_ROUTINE, LPVOID, DWORD, LPDWORD) { return (HANDLE)(ULONG_PTR)0x31; }
BOOL WINAPI GetModuleHandleExW(DWORD, LPCWSTR, HMODULE *Module) { *Module = NULL; return TRUE; }
BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE, PINIT_ONCE_FN Function, PVOID, LPVOID *) { return native_publish_queue.usable || Function(NULL, NULL, NULL); }
BOOL WINAPI SetEvent(HANDLE Event) { return TRUE; }
BOOL WINAPI ResetEvent(HANDLE Event) { return TRUE; }
DWORD WINAPI WaitForSingleObject(HANDLE Object, DWORD Timeout) { return Retired ? WAIT_OBJECT_0 : WAIT_TIMEOUT; }
DWORD WINAPI GetCurrentThreadId(VOID) { return Thread; }
DWORD WINAPI GetTickCount(VOID) { return 1; }
ULONGLONG WINAPI GetTickCount64(VOID) { return Time; }
BOOL WINAPI IsWindow(HWND Window) { return Window == OutputWindow || Window == ClientWindow; }
HANDLE WINAPI GetPropW(HWND Window, LPCWSTR Name) { return (HANDLE)(ULONG_PTR)(Window == OutputWindow); }
extern "C" DWORD_PTR NTAPI NtUserCallOneParam(DWORD_PTR Param, DWORD Routine)
{
    if (reinterpret_cast<DWM_DX_SURFACE_EXCHANGE *>(Param)->Action == DWM_DX_SURFACE_PUBLISH)
        ++Published;
    return STATUS_SUCCESS;
}

LONG WINAPI GetWindowLongW(HWND Window, int Index) { return 0; }
DWORD WINAPI GetWindowThreadProcessId(HWND Window, LPDWORD Process) { return 0; }
BOOL WINAPI IsIconic(HWND Window) { return FALSE; }
BOOL WINAPI ClientToScreen(HWND Window, LPPOINT Point) { return TRUE; }

BOOL WINAPI GetClientRect(HWND Window, LPRECT Rect)
{
    Rect->left = Rect->top = 0;
    Rect->right = 640;
    Rect->bottom = 480;
    return TRUE;
}

BOOL WINAPI EqualRect(const RECT *One, const RECT *Two) { return !memcmp(One, Two, sizeof(*One)); }
BOOL WINAPI GetWindowRect(HWND Window, LPRECT Rect) { return GetClientRect(Window, Rect); }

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

BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER *Counter)
{
    Counter->QuadPart = 1;
    return TRUE;
}

NTSTATUS WINAPI D3DKMTOpenAdapterFromGdiDisplayName(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *Open)
{
    Open->hAdapter = 7;
    Open->AdapterLuid = {5, 0};
    Open->VidPnSourceId = 0;
    return STATUS_SUCCESS;
}

NTSTATUS WINAPI D3DKMTCloseAdapter(const D3DKMT_CLOSEADAPTER *Close) { return STATUS_SUCCESS; }
NTSTATUS WINAPI D3DKMTWaitForIdle(const D3DKMT_WAITFORIDLE *Wait) { return STATUS_SUCCESS; }

NTSTATUS WINAPI D3DKMTGetDeviceState(D3DKMT_GETDEVICESTATE *State)
{
    State->ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    return STATUS_SUCCESS;
}

NTSTATUS WINAPI D3DKMTPresent(D3DKMT_PRESENT *Present)
{
    CHECK(Thread == CALLER);
    CHECK(!Locked);
    ++Presents;
    Presented = *Present;
    return PresentStatus;
}

static HRESULT
AnswerFrom(DWORD From, HANDLE Runtime)
{
    const DWORD Before = Thread;
    DXGIDDICB_PRESENT Callback = Asked;
    HRESULT Result;

    if (Dangling && !InDriver)
        return E_FAIL;
    Thread = From;
    Result = NativePresent(Runtime, &Callback);
    Thread = Before;
    return Result;
}

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock)
{
    CHECK(!Locked);
    ++Locked;
}

VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock)
{
    --Locked;
    CHECK(!Locked);
}

VOID WINAPI WakeAllConditionVariable(PCONDITION_VARIABLE Variable) { }

BOOL WINAPI SleepConditionVariableSRW(PCONDITION_VARIABLE Variable, PSRWLOCK Lock, DWORD Limit, ULONG Flags)
{
    CHECK(Locked == 1);
    ++Waits;
    --Locked;
    if (Answer == ANSWER_IN_WAIT)
    {
        if (Waits > 1)
            LateResult = AnswerFrom(WORKER, RuntimeDevice);
    }
    else
    {
        if (OldAnswers)
        {
            const DXGIDDICB_PRESENT New = Asked;

            Asked = Old;
            LateResult = AnswerFrom(WORKER, RuntimeDevice);
            Asked = New;
        }
        Time += Limit;
    }
    ++Locked;
    return Answer == ANSWER_IN_WAIT;
}

static HRESULT APIENTRY
DriverPresent(DXGI_DDI_ARG_PRESENT *Args)
{
    const char *Address = (const char *)Args->pDXGIContext;
    const char Here = 0;

    ++DriverPresents;
    CHECK(Address != NULL);
    /* The driver keeps this value, so it must not name memory that ends with the call. */
    Dangling = Address >= &Here && Address <= CallerStack;
    CHECK(!Dangling);
    Asked = {};
    Asked.pDXGIContext = Args->pDXGIContext;
    Asked.hSrcAllocation = 10;
    Asked.hContext = (HANDLE)(ULONG_PTR)PRODUCER_CONTEXT;
    InDriver = true;
    if (Answer == ANSWER_AT_ONCE)
        LateResult = AnswerFrom(CALLER, RuntimeDevice);
    if (Answer == ANSWER_AT_ONCE_FROM_WORKER)
        LateResult = AnswerFrom(WORKER, RuntimeDevice);
    InDriver = false;
    return LateResult == E_PENDING ? S_OK : LateResult;
}

static void *FactoryMethods[64];
static struct { void **Methods; } Factory = { FactoryMethods };

static ULONG WINAPI FactoryReference(void *) { return 1; }

static HRESULT WINAPI
RuntimeAllocation(HANDLE, HANDLE, D3DKMT_HANDLE *Allocation)
{
    *Allocation = 10;
    return S_OK;
}

static HRESULT WINAPI
RuntimeHandles(HANDLE, HANDLE, D3DKMT_HANDLE *Kernel, D3DKMT_HANDLE *Share)
{
    if (Kernel)
        *Kernel = 11;
    *Share = 12;
    return S_OK;
}

static HRESULT WINAPI
RuntimeEnqueue(HANDLE, HANDLE Event)
{
    ++Signals;
    Signalled = Event;
    return S_OK;
}

static HRESULT APIENTRY DriverRotate(DXGI_DDI_ARG_ROTATE_RESOURCE_IDENTITIES *) { return S_OK; }
static SIZE_T APIENTRY DriverResourceSize(D3D10DDI_HDEVICE, const D3D11DDIARG_CREATERESOURCE *) { return 1; }
static VOID APIENTRY DriverDestroy(D3D10DDI_HDEVICE, D3D10DDI_HRESOURCE) { }
static VOID APIENTRY DriverCreate(D3D10DDI_HDEVICE, const D3D11DDIARG_CREATERESOURCE *, D3D10DDI_HRESOURCE, D3D10DDI_HRTRESOURCE) { }
static HRESULT WINAPI RuntimeRegister(HANDLE, HANDLE, D3DKMT_CREATEALLOCATIONFLAGS, const void *, UINT) { return S_OK; }
static HRESULT WINAPI RuntimeRotate(HANDLE, const HANDLE *, UINT) { return S_OK; }
static HRESULT WINAPI RuntimeRelease(HANDLE, HANDLE) { return S_OK; }

static HRESULT
Show(NativeSwapChain *Chain, ANSWER How)
{
    const char Top = 0;

    Chain->foreign_known = true;
    CallerStack = &Top;
    Answer = How;
    LateResult = E_PENDING;
    Presents = Waits = 0;
    Presented = {};
    return Chain->Present(0, 0);
}

static NativeSwapChain *
CreateChain(HWND Window)
{
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC Fullscreen = {};
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGISwapChain1 *Chain = NULL;

    Fullscreen.Windowed = TRUE;
    Desc.Width = 640;
    Desc.Height = 480;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_BACK_BUFFER;
    Desc.BufferCount = BUFFERS;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    CHECK(Device->create_swapchain((IDXGIFactory *)&Factory, Window, &Desc, &Fullscreen, NULL, &Chain) == S_OK);
    return static_cast<NativeSwapChain *>(Chain);
}

static NativeDevice *
CreateDevice(void)
{
    NativeDevice *New = new NativeDevice;

    New->feature_level = D3D_FEATURE_LEVEL_11_0;
    New->context = new NativeContext(New);
    New->runtime_device = RuntimeDevice;
    New->adapter_luid = {5, 0};
    New->software_render = true;
    New->dxgi_functions.pfnPresent = DriverPresent;
    New->dxgi_functions.pfnRotateResourceIdentities = DriverRotate;
    New->rotate_resources = RuntimeRotate;
    New->functions.pfnCalcPrivateResourceSize = DriverResourceSize;
    New->functions.pfnCreateResource = DriverCreate;
    New->functions.pfnDestroyResource = DriverDestroy;
    New->functions.pfnResourceCopy = [](D3D10DDI_HDEVICE, D3D10DDI_HRESOURCE, D3D10DDI_HRESOURCE) { };
    New->register_resource = RuntimeRegister;
    New->get_single_allocation = RuntimeAllocation;
    New->get_resource_handles = RuntimeHandles;
    New->release_resource = RuntimeRelease;
    New->enqueue_event = RuntimeEnqueue;
    New->functions.pfnFlush = [](D3D10DDI_HDEVICE) { };
    return New;
}

/* An answer to a present that is over changes nothing, whatever the chain does now */
static void
AnswerLate(UINT Count)
{
    const UINT Before = Presents;

    CHECK(AnswerFrom(WORKER, RuntimeDevice) == S_OK);
    CHECK(AnswerFrom(CALLER, RuntimeDevice) == S_OK);
    CHECK(Presents == Before);
    CHECK(Count == DriverPresents);
}

/* The frame of a present reaches DWM after the driver submitted it, so after its answer */
static void
TestFrame(NativeSwapChain *Chain, ANSWER How, bool Answered)
{
    NativePublishRecord *Record;
    const UINT Before = Signals;

    Published = 0;
    CHECK(Show(Chain, How) == S_OK);
    Record = native_publish_queue.head;
    CHECK(Record != NULL);
    if (!Record)
        return;
    native_publish_queue.head = native_publish_queue.tail = NULL;
    if (How == ANSWER_NEVER)
    {
        CHECK(Signals == Before);
        if (Answered)
            CHECK(AnswerFrom(WORKER, RuntimeDevice) == S_OK);
    }
    CHECK(Signals == Before + (Answered ? 1 : 0));
    CHECK(!Answered || Signalled == Record->completion);
    Retired = Answered;
    Chain->CompletePublish(Record);
    Retired = true;
    CHECK(Published == (Answered ? 1 : 0));
    AnswerLate(DriverPresents);
    CHECK(Signals == Before + (Answered ? 1 : 0));
}

static void
TestDisplay(NativeSwapChain *Chain, bool Exclusive)
{
    const HRESULT Missing = Exclusive ? S_OK : E_FAIL;
    UINT Count = Chain->present_count, Next;

    CHECK(Show(Chain, ANSWER_AT_ONCE) == S_OK);
    CHECK(Presents == 1 && Waits == 0);
    CHECK(Presented.hSource == 10 && Presented.hContext == PRODUCER_CONTEXT);
    CHECK(Chain->present_count == ++Count);
    AnswerLate(DriverPresents);

    CHECK(Show(Chain, ANSWER_AT_ONCE_FROM_WORKER) == S_OK);
    CHECK(LateResult == S_OK);
    CHECK(Presents == 1 && Waits == 0);
    CHECK(Presented.hSource == 10 && Presented.hContext == PRODUCER_CONTEXT);
    CHECK(Chain->present_count == ++Count);

    /* The first wake has no reason, the second one brings the answer. */
    CHECK(Show(Chain, ANSWER_IN_WAIT) == S_OK);
    CHECK(LateResult == S_OK);
    CHECK(Presents == 1 && Waits == 2);
    CHECK(Presented.hSource == 10 && Presented.hContext == PRODUCER_CONTEXT);
    CHECK(Chain->present_count == ++Count);

    Next = Chain->scanout_next;
    CHECK(Show(Chain, ANSWER_NEVER) == Missing);
    CHECK(Presents == 0 && Waits == 1);
    CHECK(Chain->scanout_next == Next);
    CHECK(Chain->present_count == Count + (Exclusive ? 1 : 0));
    Count = Chain->present_count;
    Old = Asked;
    AnswerLate(DriverPresents);

    /* The answer to the old present must not stand for the next one. */
    OldAnswers = true;
    CHECK(Show(Chain, ANSWER_NEVER) == Missing);
    OldAnswers = false;
    CHECK(LateResult == S_OK);
    CHECK(Presents == 0 && Waits == 1);
    CHECK(Asked.pDXGIContext != Old.pDXGIContext);
    Count = Chain->present_count;
    CHECK(Show(Chain, ANSWER_AT_ONCE) == S_OK);
    CHECK(Presents == 1);
    CHECK(Chain->present_count == Count + 1);

    PresentStatus = STATUS_GRAPHICS_PRESENT_OCCLUDED;
    CHECK(Show(Chain, ANSWER_IN_WAIT) == DXGI_STATUS_OCCLUDED);
    CHECK(Chain->present_count == Count + 1);
    PresentStatus = STATUS_SUCCESS;
}

int
main(void)
{
    static const ANSWER All[] = { ANSWER_AT_ONCE, ANSWER_AT_ONCE_FROM_WORKER, ANSWER_NEVER, ANSWER_NEVER, ANSWER_AT_ONCE };
    NativeSwapChain *Chain;
    UINT Count = 0;

    FactoryMethods[1] = FactoryMethods[2] = (void *)FactoryReference;
    Device = CreateDevice();

    /* DWM composes a window: nobody waits for the driver, as on Windows 11. */
    Chain = CreateChain(ClientWindow);
    CHECK(!Chain->primary && !Chain->exclusive);
    for (ANSWER How : All)
    {
        CHECK(Show(Chain, How) == S_OK);
        CHECK(Presents == 0 && Waits == 0);
        CHECK(Chain->present_count == ++Count);
        AnswerLate(DriverPresents);
    }
    CHECK(Show(Chain, ANSWER_NEVER) == S_OK);
    CHECK(Chain->ResizeBuffers(0, 320, 240, DXGI_FORMAT_UNKNOWN, 0) == S_OK);
    AnswerLate(DriverPresents);

    Device->software_render = false;
    TestFrame(Chain, ANSWER_AT_ONCE, true);
    TestFrame(Chain, ANSWER_AT_ONCE_FROM_WORKER, true);
    TestFrame(Chain, ANSWER_NEVER, true);
    TestFrame(Chain, ANSWER_NEVER, false);
    TestFrame(Chain, ANSWER_AT_ONCE, true);
    Device->software_render = true;

    for (UINT i = 0; i < ARRAYSIZE(Chain->scanout); i++)
    {
        Chain->scanout[i] = Chain->buffers[0];
        Chain->scanout_allocation[i] = 10;
    }
    Chain->exclusive = true;
    TestDisplay(Chain, true);
    Chain->exclusive = false;
    for (UINT i = 0; i < ARRAYSIZE(Chain->scanout); i++)
        Chain->scanout[i] = NULL;
    CHECK(Show(Chain, ANSWER_NEVER) == S_OK);
    CHECK(Chain->Release() == 0);
    AnswerLate(DriverPresents);

    Chain = CreateChain(OutputWindow);
    CHECK(Chain->primary);
    TestDisplay(Chain, false);
    CHECK(Chain->Release() == 0);
    AnswerLate(DriverPresents);

    CHECK(AnswerFrom(WORKER, (HANDLE)(ULONG_PTR)0x51) == E_INVALIDARG);
    CHECK(Device->Release() == 0);
    CHECK(AnswerFrom(WORKER, RuntimeDevice) == E_INVALIDARG);
    CHECK(!Locked);

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
