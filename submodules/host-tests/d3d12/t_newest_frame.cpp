/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A frame without a sync interval never waits for the display behind an older one
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <limits.h>
#include <math.h>
#include <strings.h>
#include "../../../dll/directx/wine/d3d12/native12_swapchain.cpp"

#include <stdio.h>
#include <stdlib.h>

struct EVENT { BOOL Set; };
struct _TP_WAIT { HANDLE Armed; };

#define FRAMES 4
#define SURFACE(Frame) (NATIVE12_SWAPCHAIN_BUFFERS + (Frame))

static int Checks, Failures;
static Native12SwapChain *Chain;
static EVENT Latency, Idle, Wake, Stop, WorkerStop, Release[FRAMES], Scanout[FRAMES], Done[FRAMES];
static _TP_WAIT Readers[FRAMES][2];
static UINT Released, Published[FRAMES], PublishedCount, Finishing, Unregistered;
static bool Displaying, Refusing;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

extern "C" int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                           const char *Function, const int Line, const char *Format, ...) { return 0; }

class FakeFence final : public ID3D12Fence
{
public:
    UINT64 Value = 0;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **) override { return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT *, void *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetName(const WCHAR *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID, void **) override { return E_NOTIMPL; }
    UINT64 STDMETHODCALLTYPE GetCompletedValue() override { return Value; }
    HRESULT STDMETHODCALLTYPE SetEventOnCompletion(UINT64, HANDLE) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Signal(UINT64 Reached) override { Value = Reached; return S_OK; }
};

static FakeFence Fences[FRAMES];

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { CHECK(!Lock->Ptr); Lock->Ptr = Lock; }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { CHECK(Lock->Ptr != NULL); Lock->Ptr = NULL; }
VOID WINAPI AcquireSRWLockShared(PSRWLOCK Lock) { AcquireSRWLockExclusive(Lock); }
VOID WINAPI ReleaseSRWLockShared(PSRWLOCK Lock) { ReleaseSRWLockExclusive(Lock); }
DWORD WINAPI GetTickCount(void) { return 0; }
HRESULT Native12Device::RefreshRemovedReason() { return S_OK; }
BOOL WINAPI SetEvent(HANDLE Event) { static_cast<EVENT *>(Event)->Set = TRUE; return TRUE; }
BOOL WINAPI ResetEvent(HANDLE Event) { static_cast<EVENT *>(Event)->Set = FALSE; return TRUE; }
BOOL WINAPI ReleaseSemaphore(HANDLE Semaphore, LONG Count, LPLONG Previous) { CHECK(Semaphore == &Latency); Released += Count; return TRUE; }
VOID WINAPI SetThreadpoolWait(PTP_WAIT Wait, HANDLE Event, PFILETIME Timeout) { Wait->Armed = Event; }
VOID WINAPI WaitForThreadpoolWaitCallbacks(PTP_WAIT Wait, BOOL Cancel) {}

DWORD WINAPI WaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Timeout)
{
    CHECK(Count == 2 && !All);
    CHECK(!Chain->record_lock.Ptr);
    if (!static_cast<EVENT *>(Handles[1])->Set)
        return WAIT_OBJECT_0;
    static_cast<EVENT *>(Handles[1])->Set = FALSE;
    return WAIT_OBJECT_0 + 1;
}

/* The worker waits until the display thread has shown the waiting frame */
DWORD WINAPI WaitForSingleObject(HANDLE Object, DWORD Timeout)
{
    CHECK(Object == &Idle);
    if (!Timeout)
        return Idle.Set ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
    CHECK(!Displaying);
    if (!Idle.Set)
        Chain->DisplayLoop();
    CHECK(Idle.Set);
    return WAIT_OBJECT_0;
}

/* Every record is in use, so a frame that may not wait is refused */
static void
PresentRefused(void)
{
    CHECK(Chain->Present1(0, DXGI_PRESENT_DO_NOT_WAIT, NULL) == DXGI_ERROR_WAS_STILL_DRAWING);
}

/* The display takes a frame at its next refresh; the frames up to Finishing are complete before that */
extern "C" DWORD_PTR NTAPI NtUserCallOneParam(DWORD_PTR Argument, DWORD Routine)
{
    DWM_PRIMARY_PUBLICATION *Publication = reinterpret_cast<DWM_PRIMARY_PUBLICATION *>(Argument);
    UINT Frame = Publication->Frame.Slot - Chain->desc.BufferCount;

    if (Publication->Exchange.Action == DWM_DX_SURFACE_RESERVE)
        return 0;
    if (Publication->Exchange.Action == DWM_DX_SURFACE_UNREGISTER)
    {
        CHECK(!Displaying);
        ++Unregistered;
        return 0;
    }
    CHECK(!Displaying);
    CHECK(!Chain->record_lock.Ptr);
    CHECK(Publication->Exchange.Action == DWM_DX_SURFACE_PRIMARY);
    CHECK(!Release[Frame].Set);
    Published[PublishedCount++] = Frame;
    Displaying = true;
    if (Refusing)
        PresentRefused();
    for (UINT Next = Frame + 1; Next < Finishing; Next++)
    {
        UINT Before = Released;

        Chain->CompleteRecord(Next);
        CHECK(Released == Before + 1);
        CHECK(!Fences[Next].Value);
        if (Next > Frame + 1)
        {
            CHECK(Fences[Next - 1].Value == 1);
            CHECK(Release[Next - 1].Set);
        }
    }
    Finishing = 0;
    CHECK(!Fences[Frame].Value);
    Displaying = false;
    return 0;
}

static void
Prepare(UINT Complete, UINT LastInterval)
{
    memset(Release, 1, sizeof(Release));
    memset(Published, 0, sizeof(Published));
    Released = PublishedCount = 0;
    Finishing = Complete;
    Idle.Set = TRUE;
    Wake.Set = FALSE;
    Chain = static_cast<Native12SwapChain *>(calloc(1, sizeof(*Chain)));
    Chain->primaries.Count = 3 + FRAMES;
    Chain->desc.BufferCount = 3;
    Chain->latency = &Latency;
    Chain->display_idle = &Idle;
    Chain->display_wake = &Wake;
    Chain->display_stop = &Stop;
    Chain->worker_stop = &WorkerStop;
    for (UINT i = 0; i < FRAMES; i++)
    {
        Native12PresentRecord &Record = Chain->records[i];

        Fences[i].Value = 0;
        Done[i].Set = TRUE;
        Record.independent = true;
        Record.interval = i == FRAMES - 1 ? LastInterval : 0;
        Record.buffer = SURFACE(i);
        Record.release_value = 1;
        Record.exchange.Window = 1;
        Chain->record_events[i] = &Done[i];
        Chain->release_events[SURFACE(i)] = &Release[i];
        Chain->scanout_done[SURFACE(i)] = &Scanout[i];
        Chain->release_fences[SURFACE(i)] = &Fences[i];
        Chain->release_waits[SURFACE(i)].readers[0] = &Readers[i][0];
        Chain->release_waits[SURFACE(i)].readers[1] = &Readers[i][1];
    }
}

static void
TestDisplayBusy(UINT Complete)
{
    Prepare(Complete, 0);
    Chain->CompleteRecord(0);
    CHECK(Released == 1 && !PublishedCount && !Idle.Set);
    Chain->DisplayLoop();
    CHECK(Idle.Set && !Chain->newest_waiting);
    CHECK(PublishedCount == (Complete > 1 ? 2 : 1));
    CHECK(Published[0] == 0);
    if (Complete > 1)
        CHECK(Published[1] == Complete - 1);
    CHECK(Released == Complete);
    free(Chain);
}

static void
TestSyncAfterNewest(void)
{
    Prepare(0, 1);
    Chain->CompleteRecord(0);
    Chain->CompleteRecord(1);
    CHECK(!PublishedCount && Fences[0].Value == 1 && !Fences[1].Value);
    Chain->CompleteRecord(FRAMES - 1);
    CHECK(PublishedCount == 2 && Published[0] == 1 && Published[1] == FRAMES - 1);
    CHECK(Released == 3);
    free(Chain);
}

static void
TestRefusedDuringFirst(void)
{
    Prepare(1, 0);
    Chain->device = static_cast<Native12Device *>(calloc(1, sizeof(*Chain->device)));
    Chain->foreign_known = true;
    Chain->fullscreen_desc.Windowed = TRUE;
    Chain->worker = Chain->display = &Stop;
    Chain->surface_reserved = 1;
    memset(Chain->record_busy, 1, sizeof(Chain->record_busy));
    Unregistered = 0;
    Refusing = true;
    Chain->CompleteRecord(0);
    PresentRefused();
    CHECK(!Unregistered && Chain->surface_reserved);
    Chain->DisplayLoop();
    CHECK(PublishedCount == 1 && !Unregistered && Chain->surface_reserved);
    Chain->publication = {};
    PresentRefused();
    CHECK(Unregistered == 1 && !Chain->surface_reserved);
    Refusing = false;
    free(Chain->device);
    free(Chain);
}

int
main(void)
{
    for (UINT Complete = 1; Complete <= FRAMES; Complete++)
        TestDisplayBusy(Complete);
    TestSyncAfterNewest();
    TestRefusedDuringFirst();

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
