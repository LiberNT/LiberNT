/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A Direct3D 11 present that may not wait is refused only when no buffer is free for the next frame
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <limits.h>
#include <math.h>
#include <setjmp.h>
#include <strings.h>
#include "../../../dll/directx/wine/d3d11/native.cpp"

#include <stdio.h>
#include <stdlib.h>

struct EVENT { BOOL Set; };

#define MAX_BUFFERS 5
#define SHOWN 1
#define NEXT 2

static const HWND Window = (HWND)(ULONG_PTR)0x20;

static int Checks, Failures;
static NativeDevice *Device;
static NativeSwapChain *Chain;
static EVENT Latency, Idle, Wake, Stop, Thread, Release[MAX_BUFFERS + 1], Done[MAX_BUFFERS + 1];
static struct { HANDLE Resource; D3DKMT_HANDLE Share; } Identity[2 * MAX_BUFFERS];
static UINT Buffers, Released, Blocked, Presents, Sent[4], SentCount, Joined;
static LPTHREAD_START_ROUTINE Started;
static LPVOID StartedContext;
static jmp_buf ThreadExit;
static UINT Creates, FailingCreate;
static bool Adding, NoScanout;
static EVENT *GivenBack[4];
static UINT GivenBackCount, Waits, FailingRotate;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

#define CHECK_CASE(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s (%u buffers, spare %u, busy %x, interval %u, flags %x)\n", \
         __FILE__, __LINE__, #Condition, Count, Spare, Busy, Interval, Flags); ++Failures; } } while (0)

extern "C" int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                           const char *Function, const int Line, const char *Format, ...) { return 0; }

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { free(Block); return TRUE; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)(ULONG_PTR)0x10; }
HANDLE WINAPI GetCurrentProcess(VOID) { return (HANDLE)(LONG_PTR)-1; }
VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section) { }
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { }
VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section) { }
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI WakeAllConditionVariable(PCONDITION_VARIABLE Variable) { }
ULONGLONG WINAPI GetTickCount64(VOID) { return 1; }
DWORD WINAPI GetCurrentThreadId(VOID) { return 1; }
BOOL WINAPI IsWindow(HWND Handle) { return Handle == Window; }
BOOL WINAPI IsIconic(HWND Handle) { return FALSE; }
HANDLE WINAPI GetPropW(HWND Handle, LPCWSTR Name) { return NULL; }
HMONITOR WINAPI MonitorFromWindow(HWND Handle, DWORD Flags) { return Adding ? (HMONITOR)(ULONG_PTR)0x30 : NULL; }
LONG WINAPI GetWindowLongW(HWND Handle, INT Index) { return 0; }
DWORD WINAPI GetTickCount(VOID) { return 1; }
BOOL WINAPI FreeLibrary(HMODULE Module) { return TRUE; }
VOID WINAPI FreeLibraryAndExitThread(HMODULE Module, DWORD Code) { longjmp(ThreadExit, 1); }
BOOL WINAPI EqualRect(const RECT *First, const RECT *Second) { return !memcmp(First, Second, sizeof(*First)); }
BOOL WINAPI CloseHandle(HANDLE Object) { return TRUE; }
BOOL WINAPI SetEvent(HANDLE Event) { if (Event) static_cast<EVENT *>(Event)->Set = TRUE; return TRUE; }
BOOL WINAPI ResetEvent(HANDLE Event) { static_cast<EVENT *>(Event)->Set = FALSE; return TRUE; }
BOOL WINAPI ReleaseSemaphore(HANDLE Semaphore, LONG Count, LPLONG Previous) { CHECK(Semaphore == &Latency); Released += Count; return TRUE; }
BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER *Counter) { Counter->QuadPart = 1; return TRUE; }
BOOL WINAPI RegisterWaitForSingleObject(PHANDLE Wait, HANDLE Object, WAITORTIMERCALLBACK Callback, PVOID Context, ULONG Timeout, ULONG Flags) { return FALSE; }

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL Set, LPCWSTR Name)
{
    EVENT *Event = static_cast<EVENT *>(calloc(1, sizeof(*Event)));

    Event->Set = Set;
    return Event;
}

BOOL WINAPI DuplicateHandle(HANDLE Process, HANDLE Source, HANDLE Target, LPHANDLE Copy, DWORD Access, BOOL Inherit, DWORD Options)
{
    *Copy = Source;
    return TRUE;
}

BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR Name, HMODULE *Module)
{
    *Module = (HMODULE)(ULONG_PTR)0x40;
    return TRUE;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Attributes, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Context, DWORD Flags, LPDWORD Id)
{
    CHECK(!Started);
    Started = Start;
    StartedContext = Context;
    return (HANDLE)(ULONG_PTR)0x50;
}

BOOL WINAPI GetMonitorInfoW(HMONITOR Monitor, LPMONITORINFO Info)
{
    Info->rcMonitor.left = Info->rcMonitor.top = 0;
    Info->rcMonitor.right = 640;
    Info->rcMonitor.bottom = 480;
    return TRUE;
}

NTSTATUS WINAPI D3DKMTOpenAdapterFromGdiDisplayName(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *Open)
{
    Open->hAdapter = 7;
    Open->AdapterLuid = Device->adapter_luid;
    Open->VidPnSourceId = 0;
    return STATUS_SUCCESS;
}

NTSTATUS WINAPI D3DKMTCloseAdapter(const D3DKMT_CLOSEADAPTER *Close) { return STATUS_SUCCESS; }

NTSTATUS WINAPI D3DKMTQueryAdapterInfo(CONST D3DKMT_QUERYADAPTERINFO *Query)
{
    if (Query->Type == KMTQAITYPE_ADAPTERTYPE)
    {
        D3DKMT_ADAPTERTYPE *Type = static_cast<D3DKMT_ADAPTERTYPE *>(Query->pPrivateDriverData);

        Type->RenderSupported = Type->DisplaySupported = 1;
        return STATUS_SUCCESS;
    }
    CHECK(Query->Type == KMTQAITYPE_CURRENTDISPLAYMODE);
    D3DKMT_DISPLAYMODE &Mode = static_cast<D3DKMT_CURRENTDISPLAYMODE *>(Query->pPrivateDriverData)->DisplayMode;
    Mode.Width = 640;
    Mode.Height = 480;
    Mode.Format = D3DDDIFMT_A8R8G8B8;
    Mode.RefreshRate.Numerator = 60;
    Mode.RefreshRate.Denominator = 1;
    Mode.ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
    Mode.DisplayOrientation = D3DDDI_ROTATION_IDENTITY;
    return STATUS_SUCCESS;
}

/* Every wait here is for a buffer that nobody gives back, so a wait with a timeout is one the program would see */
DWORD WINAPI WaitForSingleObject(HANDLE Object, DWORD Timeout)
{
    if (Object == &Thread)
    {
        CHECK(Stop.Set);
        ++Joined;
        return WAIT_OBJECT_0;
    }
    if (static_cast<EVENT *>(Object)->Set)
        return WAIT_OBJECT_0;
    if (Timeout)
        ++Blocked;
    return WAIT_TIMEOUT;
}

DWORD WINAPI WaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Timeout)
{
    if (Handles[0] != &Stop)
    {
        CHECK(!All && Timeout == 5000);
        if (Waits == GivenBackCount)
        {
            ++Blocked;
            return WAIT_TIMEOUT;
        }
        EVENT *Event = GivenBack[Waits++];
        for (DWORD i = 0; i < Count; i++)
        {
            CHECK(!static_cast<EVENT *>(Handles[i])->Set);
            if (Handles[i] != Event)
                continue;
            Event->Set = TRUE;
            return WAIT_OBJECT_0 + i;
        }
        CHECK(!"waits for every buffer that can come back");
        return WAIT_TIMEOUT;
    }
    if (!static_cast<EVENT *>(Handles[1])->Set)
        return WAIT_OBJECT_0;
    static_cast<EVENT *>(Handles[1])->Set = FALSE;
    return WAIT_OBJECT_0 + 1;
}

BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE Once, PINIT_ONCE_FN Function, PVOID Parameter, LPVOID *Context)
{
    native_publish_queue.usable = true;
    return TRUE;
}

NTSTATUS WINAPI D3DKMTGetDeviceState(D3DKMT_GETDEVICESTATE *State)
{
    State->ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    return STATUS_SUCCESS;
}

extern "C" DWORD_PTR NTAPI NtUserCallOneParam(DWORD_PTR Argument, DWORD Routine)
{
    DWM_DX_SURFACE_EXCHANGE *Exchange = reinterpret_cast<DWM_DX_SURFACE_EXCHANGE *>(Argument);

    if (Exchange->Action == DWM_DX_SURFACE_PRIMARY)
        Sent[SentCount++] = Exchange->GlobalShare;
    else
        CHECK(Exchange->Action == DWM_DX_SURFACE_RESERVE);
    return STATUS_SUCCESS;
}

static UINT
Find(HANDLE Resource)
{
    for (UINT i = 0; i < Buffers; i++)
        if (Identity[i].Resource == Resource)
            return i;
    if (Adding && Buffers < ARRAYSIZE(Identity))
    {
        Identity[Buffers].Resource = Resource;
        Identity[Buffers].Share = 100 + Buffers;
        return Buffers++;
    }
    CHECK(!"known resource");
    return 0;
}

static HRESULT WINAPI
RuntimeHandles(HANDLE Runtime, HANDLE Resource, D3DKMT_HANDLE *Kernel, D3DKMT_HANDLE *Share)
{
    *Share = Identity[Find(Resource)].Share;
    return S_OK;
}

static HRESULT WINAPI
RuntimeAllocation(HANDLE Runtime, HANDLE Resource, D3DKMT_HANDLE *Allocation)
{
    *Allocation = Identity[Find(Resource)].Share;
    return S_OK;
}

static HRESULT WINAPI
RuntimeRotate(HANDLE Runtime, const HANDLE *Resources, UINT Count)
{
    D3DKMT_HANDLE First = Identity[Find(Resources[0])].Share;

    for (UINT i = 0; i + 1 < Count; i++)
        Identity[Find(Resources[i])].Share = Identity[Find(Resources[i + 1])].Share;
    Identity[Find(Resources[Count - 1])].Share = First;
    return S_OK;
}

static HRESULT WINAPI RuntimeSetEvent(HANDLE Runtime, HANDLE Event) { return SetEvent(Event) ? S_OK : E_FAIL; }
static HRESULT APIENTRY DriverRotate(DXGI_DDI_ARG_ROTATE_RESOURCE_IDENTITIES *) { return FailingRotate && !--FailingRotate ? DXGI_ERROR_DRIVER_INTERNAL_ERROR : S_OK; }
static VOID APIENTRY DriverFlush(D3D10DDI_HDEVICE) { }
static SIZE_T APIENTRY DriverResourceSize(D3D10DDI_HDEVICE, const D3D11DDIARG_CREATERESOURCE *) { return 1; }
static VOID APIENTRY DriverDestroy(D3D10DDI_HDEVICE, D3D10DDI_HRESOURCE) { }
static HRESULT WINAPI RuntimeRegister(HANDLE, HANDLE, D3DKMT_CREATEALLOCATIONFLAGS, const void *, UINT) { return S_OK; }
static HRESULT WINAPI RuntimeRelease(HANDLE, HANDLE) { return S_OK; }

static VOID APIENTRY
DriverCreate(D3D10DDI_HDEVICE, const D3D11DDIARG_CREATERESOURCE *Args, D3D10DDI_HRESOURCE, D3D10DDI_HRTRESOURCE)
{
    if (Creates++ != FailingCreate)
        return;
    CHECK(Args->pPrimaryDesc);
    if (NoScanout)
        Args->pPrimaryDesc->DriverFlags |= DXGI_DDI_PRIMARY_DRIVER_FLAG_NO_SCANOUT;
    else
        Device->operation_error = E_OUTOFMEMORY;
}

static HRESULT APIENTRY
DriverPresent(DXGI_DDI_ARG_PRESENT *Args)
{
    DXGIDDICB_PRESENT Callback = {};

    ++Presents;
    Callback.pDXGIContext = Args->pDXGIContext;
    Callback.hSrcAllocation = Device->pending_present->source_allocation;
    return NativePresent(Device->runtime_device, &Callback);
}

static void *FactoryMethods[64];
static struct { void **Methods; } Factory = { FactoryMethods };
static ULONG WINAPI FactoryReference(void *) { return 1; }

static void
Start(UINT Count, UINT Spare)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = {};

    Buffers = Count + Spare;
    Released = Blocked = Presents = SentCount = Waits = GivenBackCount = 0;
    Device->pending_releases = 0;
    native_publish_queue.head = native_publish_queue.tail = NULL;
    Idle.Set = TRUE;
    Wake.Set = Stop.Set = FALSE;
    Desc.Width = 640;
    Desc.Height = 480;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = Count;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    Desc.Flags = Spare ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    Chain = new NativeSwapChain(Device, (IDXGIFactory *)&Factory, Window);
    Chain->desc = Desc;
    Chain->fullscreen_desc.Windowed = TRUE;
    Chain->foreign_known = true;
    Chain->spare = Spare;
    Chain->latency_semaphore = &Latency;
    Chain->max_latency = 3;
    Chain->display = &Thread;
    Chain->display_idle = &Idle;
    Chain->display_wake = &Wake;
    Chain->display_stop = &Stop;
    Chain->primaries.Count = Buffers;
    for (UINT i = 0; i < Buffers; i++)
    {
        NativeTexture2D *Texture = new NativeTexture2D(Device);

        Texture->desc.Width = Desc.Width;
        Texture->desc.Height = Desc.Height;
        Texture->desc.Format = Desc.Format;
        Texture->chain = Chain;
        Texture->Retain();
        Texture->Release();
        Chain->buffers[i] = Texture;
        Identity[i].Resource = Texture->runtime_handle.handle;
        Identity[i].Share = i + 1;
        Release[i + 1].Set = Done[i + 1].Set = TRUE;
        Chain->release_shares[i] = Chain->primaries.Shares[i] = i + 1;
        Chain->release_events[i] = &Release[i + 1];
        Chain->scanout_done[i] = &Done[i + 1];
    }
}

static UINT
BackBuffer(void)
{
    return Identity[Find(Chain->buffers[0]->runtime_handle.handle)].Share;
}

static bool
IsBusy(UINT Share)
{
    return !Release[Share].Set || !Done[Share].Set;
}

/* Busy has a bit for each buffer behind the back buffer. DWM holds a buffer, or only the display still reads it. */
static void
TestPresent(UINT Count, UINT Spare, UINT Busy, bool OnScreen, UINT Interval, UINT Flags)
{
    UINT Usable = Interval ? NEXT : Count + Spare, Next = 0;
    bool Refused, Waited;

    Start(Count, Spare);
    for (UINT Share = NEXT; Share <= Buffers; Share++)
        if (Busy & (1u << (Share - NEXT)))
            (OnScreen ? Done : Release)[Share].Set = FALSE;
    for (UINT Share = Usable; Share >= NEXT; Share--)
        if (!IsBusy(Share))
            Next = Share;
    Refused = (Flags & DXGI_PRESENT_DO_NOT_WAIT) && !Next;
    Waited = !Next && !Refused && !Interval && Buffers > 2;

    HRESULT Result = Chain->Present1(Interval, Flags, NULL);
    CHECK_CASE(Result == (Refused ? DXGI_ERROR_WAS_STILL_DRAWING : S_OK));
    CHECK_CASE(Blocked == Waited);
    if (Result != S_OK)
    {
        CHECK_CASE(!Presents && !Chain->queued_publishes && !Chain->present_count && !Released);
        CHECK_CASE(BackBuffer() == SHOWN && !IsBusy(SHOWN));
        Release[NEXT].Set = Done[NEXT].Set = TRUE;
        Next = NEXT;
        CHECK_CASE(Chain->Present1(Interval, Flags, NULL) == S_OK);
    }
    CHECK_CASE(Presents == 1 && Chain->present_count == 1);
    CHECK_CASE(Chain->queued_publishes == 1 && native_publish_queue.head);
    CHECK_CASE(native_publish_queue.head && native_publish_queue.head->exchange.GlobalShare == SHOWN);
    CHECK_CASE(IsBusy(SHOWN));
    /* Without a free buffer, also after the time limit, the program gets the next one, and its first use of it waits */
    CHECK_CASE(BackBuffer() == (Next ? Next : NEXT));
    CHECK_CASE(!Chain->buffers[0]->pending_release == !!Next);
    CHECK_CASE(Blocked == Waited);
}

/* The display holds an old frame while two more are presented; they reach it in order and the program never waits */
static void
TestTwoFrames(void)
{
    UINT First;

    Start(3, 1);
    Done[NEXT].Set = FALSE;
    Release[3].Set = FALSE;
    CHECK(Chain->Present1(0, DXGI_PRESENT_DO_NOT_WAIT, NULL) == S_OK);
    CHECK(BackBuffer() == 4);
    CHECK(Chain->Present1(0, DXGI_PRESENT_DO_NOT_WAIT, NULL) == DXGI_ERROR_WAS_STILL_DRAWING);
    CHECK(Chain->present_count == 1 && Chain->queued_publishes == 1);
    First = Released;
    while (native_publish_queue.head)
    {
        NativePublishRecord *Record = native_publish_queue.head;

        native_publish_queue.head = Record->next;
        Chain->CompletePublish(Record);
        Chain->DisplayLoop();
    }
    native_publish_queue.tail = NULL;
    CHECK(Released == First + 1);
    Release[3].Set = TRUE;
    CHECK(Chain->Present1(0, DXGI_PRESENT_DO_NOT_WAIT, NULL) == S_OK);
    CHECK(BackBuffer() == 3);
    CHECK(Chain->present_count == 2);
    if (!native_publish_queue.head)
        return;
    Chain->CompletePublish(native_publish_queue.head);
    Chain->DisplayLoop();
    CHECK(Released == First + 2);
    CHECK(SentCount == 2 && Sent[0] == SHOWN && Sent[1] == 4);
    CHECK(!Done[NEXT].Set && !Blocked);
}

/* Present returns with the first buffer that DWM and the display have both given back */
static void
TestFirstFree(UINT Share, bool OnScreen)
{
    Start(3, 1);
    for (UINT Busy = NEXT; Busy <= Buffers; Busy++)
        Release[Busy].Set = Done[Busy].Set = FALSE;
    if (OnScreen)
        GivenBack[GivenBackCount++] = &Release[Share];
    else
        Release[Share].Set = TRUE;
    GivenBack[GivenBackCount++] = &Done[Share];
    CHECK(Chain->Present1(0, 0, NULL) == S_OK);
    CHECK(!Blocked && Waits == GivenBackCount);
    CHECK(BackBuffer() == Share);
    CHECK(!Chain->buffers[0]->pending_release && !Chain->buffers[0]->pending_scanout && !Device->pending_releases);
    for (UINT Busy = SHOWN; Busy <= Buffers; Busy++)
        CHECK(IsBusy(Busy) == (Busy != Share));
}

enum { DRAW, DRAW_THEN_COPY, TOUCH_NOTHING };

/* A draw, a dispatch or a command list writes the back buffer without a call that the chain sees. What it
 * wrote is what the next Present shows, also when another buffer comes back in the meantime. */
static void
TestDrawnBuffer(UINT First, UINT Second, UINT Use, bool InTime)
{
    UINT Drawn;

    Start(3, 1);
    for (UINT Busy = NEXT; Busy <= Buffers; Busy++)
        Done[Busy].Set = FALSE;
    if (InTime)
        GivenBack[GivenBackCount++] = &Done[First];
    CHECK(Chain->Present1(0, 0, NULL) == S_OK);
    Drawn = BackBuffer();
    if (InTime)
        CHECK(!IsBusy(Drawn));
    Done[Second].Set = TRUE;
    if (!InTime)
        Done[Drawn].Set = TRUE;
    if (Use == DRAW_THEN_COPY)
    {
        NativeWaitPendingRelease(Chain->buffers[0]);
        CHECK(BackBuffer() == Drawn);
    }
    CHECK(Chain->Present1(0, 0, NULL) == S_OK);
    CHECK(Presents == 2 && native_publish_queue.tail);
    CHECK(native_publish_queue.tail && native_publish_queue.tail->exchange.GlobalShare == Drawn);
    CHECK(BackBuffer() != Drawn);
}

/* With VSync the frames are shown in order, and the program waits for the next buffer when it uses it */
static void
TestOwnBuffer(void)
{
    NativeTexture2D *Buffer;

    Start(3, 1);
    Release[NEXT].Set = Done[NEXT].Set = FALSE;
    CHECK(Chain->Present1(1, 0, NULL) == S_OK);
    Buffer = Chain->buffers[0];
    CHECK(Buffer->pending_release == &Release[NEXT] && Buffer->pending_scanout == &Done[NEXT]);
    Release[NEXT].Set = Done[NEXT].Set = TRUE;
    NativeWaitPendingRelease(Buffer);
    CHECK(!Blocked && !Waits);
    CHECK(BackBuffer() == NEXT);
    CHECK(!Buffer->pending_release && !Buffer->pending_scanout && !Device->pending_releases);
}

/* A buffer that can't be taken is an error of the driver, not a reason to wait for another one */
static void
TestRefusedSwap(void)
{
    Start(3, 1);
    Done[NEXT].Set = FALSE;
    FailingRotate = 2;
    CHECK(Chain->Present1(0, 0, NULL) == DXGI_ERROR_DRIVER_INTERNAL_ERROR);
    CHECK(!Blocked && !Waits && !FailingRotate);
    CHECK(Device->removed.Reason() == DXGI_ERROR_DRIVER_INTERNAL_ERROR);
}

/* A thread that ends needs the loader lock, which the program can hold while it gives the chain back */
static void
TestLastRelease(bool Running)
{
    Start(3, 1);
    if (!Running)
        Chain->display = NULL;
    Joined = 0;
    Started = NULL;
    CHECK(Chain->Release() == 0);
    CHECK(!Joined);
    CHECK(!Started == !Running);
    if (Started && !setjmp(ThreadExit))
        Started(StartedContext);
    CHECK(Joined == (Running ? 1u : 0u));
    CHECK(Stop.Set == (Running ? TRUE : FALSE));
}

/* The spare buffer is an extra: a chain that cannot have it still shows its own buffers directly */
static void
TestSpareMissing(UINT Count, UINT Failing, bool Scanout)
{
    DXGI_SWAP_CHAIN_DESC1 Desc;
    bool Direct = Failing >= Count, Spare = Failing > Count;

    Start(Count, 0);
    Desc = Chain->desc;
    Desc.BufferUsage = DXGI_USAGE_BACK_BUFFER;
    Desc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    Adding = true;
    Creates = 0;
    FailingCreate = Failing;
    NoScanout = Scanout;
    Device->operation_error = S_OK;
    CHECK(Chain->AllocateBuffers(Desc, TRUE) == S_OK);
    Adding = false;
    CHECK(Creates == (Direct ? Count + 1 : Failing + 1 + Count));
    CHECK(Chain->primaries.Count == (Direct ? Count + Spare : 0));
    CHECK(Chain->spare == (Spare ? 1u : 0u));
    for (UINT i = 0; i < ARRAYSIZE(Chain->buffers); i++)
    {
        CHECK(!Chain->buffers[i] == (i >= Count + Spare));
        CHECK(!Chain->scanout_done[i] == (i >= Chain->primaries.Count));
    }
}

int
main(void)
{
    FactoryMethods[1] = FactoryMethods[2] = (void *)FactoryReference;
    Device = new NativeDevice;
    Device->context = new NativeContext(Device);
    Device->dxgi_functions.pfnPresent = DriverPresent;
    Device->dxgi_functions.pfnRotateResourceIdentities = DriverRotate;
    Device->functions.pfnFlush = DriverFlush;
    Device->rotate_resources = RuntimeRotate;
    Device->get_resource_handles = RuntimeHandles;
    Device->get_single_allocation = RuntimeAllocation;
    Device->enqueue_event = RuntimeSetEvent;
    Device->feature_level = D3D_FEATURE_LEVEL_11_0;
    Device->functions.pfnCalcPrivateResourceSize = DriverResourceSize;
    Device->functions.pfnCreateResource = DriverCreate;
    Device->functions.pfnDestroyResource = DriverDestroy;
    Device->register_resource = RuntimeRegister;
    Device->release_resource = RuntimeRelease;

    for (UINT Count = 3; Count <= 4; Count++)
        for (UINT Spare = 0; Spare <= 1; Spare++)
            for (UINT Busy = 0; Busy < 1u << (Count + Spare - 1); Busy++)
                for (UINT Case = 0; Case < 8; Case++)
                    TestPresent(Count, Spare, Busy, Case & 1, Case >> 1 & 1, Case & 4 ? DXGI_PRESENT_DO_NOT_WAIT : 0);
    TestTwoFrames();
    for (UINT Share = NEXT; Share <= 4; Share++)
        for (UINT Case = 0; Case < 2; Case++)
            TestFirstFree(Share, Case);
    for (UINT First = NEXT; First <= 4; First++)
        for (UINT Second = NEXT; Second <= 4; Second++)
            for (UINT Use = DRAW; Use <= TOUCH_NOTHING; Use++)
                if (First != Second)
                {
                    TestDrawnBuffer(First, Second, Use, true);
                    TestDrawnBuffer(First, Second, Use, false);
                }
    TestOwnBuffer();
    TestLastRelease(false);
    TestLastRelease(true);
    for (UINT Count = 2; Count <= 4; Count++)
        for (UINT Failing = 0; Failing <= Count + 1; Failing++)
            for (UINT Case = 0; Case < 2; Case++)
                TestSpareMissing(Count, Failing, Case);
    TestRefusedSwap();

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
