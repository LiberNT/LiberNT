/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display buffer that is used again before both readers left it is released once, by its new readers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <limits.h>
#include <math.h>
#include <strings.h>
#include "../../../dll/directx/wine/d3d12/native12_swapchain.cpp"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>

struct EVENT { BOOL Set; };
struct _TP_WAIT { HANDLE Armed; BOOL Pending, Again; };

static int Checks, Failures;
static jmp_buf AssertionFailed;
static _TP_WAIT Waits[2];
static Native12ReleaseWait *Release;
/* The reader that leaves the first frame just before the given call into the pool while the second one is armed */
static UINT Step, SignalStep, SignalReader;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

extern "C" int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                           const char *Function, const int Line, const char *Format, ...) { return 0; }

extern "C" void __assert_fail(const char *Expression, const char *File, unsigned Line, const char *Function) noexcept(false)
{
    longjmp(AssertionFailed, 1);
}

static void
Run(UINT Reader)
{
    Waits[Reader].Pending = FALSE;
    Native12ReaderDone(NULL, Release, &Waits[Reader], WAIT_OBJECT_0);
}

static void
Deliver(void)
{
    for (UINT i = 0; i < ARRAYSIZE(Waits); i++)
    {
        EVENT *Event = static_cast<EVENT *>(Waits[i].Armed);

        if (!Event || !Event->Set)
            continue;
        Waits[i].Armed = NULL;
        Waits[i].Pending = TRUE;
    }
}

static void
Advance(void)
{
    if (++Step == SignalStep && Waits[SignalReader].Armed && !Waits[SignalReader].Again)
    {
        static_cast<EVENT *>(Waits[SignalReader].Armed)->Set = TRUE;
        Deliver();
        if (Waits[SignalReader].Pending)
            Run(SignalReader);
    }
}

VOID WINAPI SetThreadpoolWait(PTP_WAIT Wait, HANDLE Event, PFILETIME Timeout)
{
    Advance();
    Wait->Armed = Event;
    Wait->Again = TRUE;
}

VOID WINAPI WaitForThreadpoolWaitCallbacks(PTP_WAIT Wait, BOOL Cancel)
{
    Advance();
    if (Cancel)
        Wait->Pending = FALSE;
    else if (Wait->Pending)
        Run((UINT)(Wait - Waits));
}

class FakeFence final : public ID3D12Fence
{
public:
    UINT Signals = 0;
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
    HRESULT STDMETHODCALLTYPE Signal(UINT64 Reached) override { ++Signals; Value = Reached; return S_OK; }
};

/* Left: bit n is set when reader n already left the first frame. Late: the step at which another reader leaves it. */
static void
TestReuse(UINT Left, UINT LateReader, UINT Late, BOOL Published)
{
    Native12SwapChain *Chain = static_cast<Native12SwapChain *>(calloc(1, sizeof(*Chain)));
    EVENT Events[2] = {};
    FakeFence Fence;

    memset(Waits, 0, sizeof(Waits));
    SignalStep = 0;
    Release = &Chain->release_waits[0];
    Release->readers[0] = &Waits[0];
    Release->readers[1] = &Waits[1];
    Chain->release_fences[0] = &Fence;
    Chain->release_events[0] = &Events[0];
    Chain->scanout_done[0] = &Events[1];
    Chain->primaries.Count = 2;

    if (setjmp(AssertionFailed))
    {
        CHECK(!"an assertion of the runtime failed");
        return;
    }
    Chain->ArmRelease(0, 1, true);
    CHECK(Fence.Signals == 0 && Waits[0].Armed && Waits[1].Armed);
    for (UINT i = 0; i < ARRAYSIZE(Waits); i++)
    {
        Events[i].Set = (Left >> i) & 1;
        Deliver();
        if (Waits[i].Pending)
            Run(i);
    }
    CHECK(Fence.Signals == (Left == 3));

    Events[0].Set = Events[1].Set = FALSE;
    Waits[0].Again = Waits[1].Again = FALSE;
    Step = 0;
    SignalStep = Late;
    SignalReader = LateReader;
    Chain->ArmRelease(0, 2, Published);
    SignalStep = 0;
    Events[0].Set = Events[1].Set = FALSE;
    if (Published)
    {
        CHECK(Fence.Value < 2);
        Events[1].Set = TRUE;
        Deliver();
        if (Waits[1].Pending)
            Run(1);
        CHECK(Fence.Value < 2);
        Events[0].Set = TRUE;
        Deliver();
        if (Waits[0].Pending)
            Run(0);
    }
    CHECK(Fence.Value == 2);
    CHECK(!Waits[0].Armed && !Waits[1].Armed);
    CHECK(Fence.Signals <= 2);
    free(Chain);
}

int
main(void)
{
    for (UINT Left = 0; Left < 4; Left++)
        for (UINT Published = 0; Published < 2; Published++)
        {
            TestReuse(Left, 0, 0, Published);
            for (UINT Reader = 0; Reader < 2; Reader++)
                for (UINT Late = 1; Late <= 6; Late++)
                    if (!((Left >> Reader) & 1))
                        TestReuse(Left, Reader, Late, Published);
        }

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
