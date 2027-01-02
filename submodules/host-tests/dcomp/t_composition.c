/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lifetime, arrangement and failure handling of the Windows.UI.Composition trees
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<malloc.h>)
#include <malloc.h>
#endif

static void *Allocate(size_t Count, size_t Size);
static void *Resize(void *Block, size_t Size);
static void Free(void *Block);
#define malloc(Size) Allocate(1, Size)
#define calloc(Count, Size) Allocate(Count, Size)
#define realloc(Block, Size) Resize(Block, Size)
#define free(Block) Free(Block)
#define WINE_NO_TRACE_MSGS
#define WINE_NO_DEBUG_MSGS
#include "dll/directx/wine/dcomp/composition.c"
#undef malloc
#undef calloc
#undef realloc
#undef free

static UINT Checks, Failures;
#define CHECK(Test, ...) do { \
    ++Checks; \
    if (!(Test)) { ++Failures; printf("line %d: %s: ", __LINE__, #Test); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

/* Freed blocks stay readable, so that a second use is a failed check and not a crash */
typedef struct _BLOCK
{
    size_t Size;
    BOOL Dead;
    DECLSPEC_ALIGN(16) UCHAR Data[1];
} BLOCK;
static UINT Live;

static BLOCK *BlockOf(void *Data)
{
    return CONTAINING_RECORD(Data, BLOCK, Data);
}

static void *Allocate(size_t Count, size_t Size)
{
    BLOCK *Block = calloc(1, sizeof(*Block) + Count * Size);

    Block->Size = Count * Size;
    ++Live;
    return Block->Data;
}

static void Free(void *Data)
{
    if (!Data)
        return;
    CHECK(!BlockOf(Data)->Dead, "a block was freed twice");
    BlockOf(Data)->Dead = TRUE;
    --Live;
}

static void *Resize(void *Data, size_t Size)
{
    void *Larger = Allocate(1, Size);

    if (Data)
        memcpy(Larger, Data, min(Size, BlockOf(Data)->Size));
    Free(Data);
    return Larger;
}

/* Time, the thread pool and the frames of DWM move only when the test moves them */
static LONGLONG Now = 1000000;
typedef struct { PTP_TIMER_CALLBACK Routine; void *Context; BOOL Pending; UINT Due, Closed; } TIMER;
static TIMER Timers[16];
static UINT TimerCount;
static struct { PTP_SIMPLE_CALLBACK Routine; void *Context; } Work[16];
static UINT WorkCount;
static UINT Frames;
static void (*OnFrame)(void);

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, int Line,
                const char *Format, ...)
{
    return 1;
}

BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER *Value) { Value->QuadPart = Now; return TRUE; }
BOOL WINAPI QueryPerformanceFrequency(LARGE_INTEGER *Value) { Value->QuadPart = 1000; return TRUE; }
DWORD WINAPI GetCurrentThreadId(void) { return 1; }
DWORD WINAPI GetLastError(void) { return 0; }
VOID WINAPI Sleep(DWORD Milliseconds) { CHECK(FALSE, "a wait without DwmFlush"); }

PTP_TIMER WINAPI CreateThreadpoolTimer(PTP_TIMER_CALLBACK Routine, PVOID Context, PTP_CALLBACK_ENVIRON Environment)
{
    TIMER *Timer = &Timers[TimerCount++];

    *Timer = (TIMER){ Routine, Context };
    return (PTP_TIMER)Timer;
}

BOOL WINAPI SetThreadpoolTimerEx(PTP_TIMER Object, PFILETIME Time, DWORD Period, DWORD Window)
{
    TIMER *Timer = (TIMER *)Object;
    const BOOL WasPending = Timer->Pending;

    CHECK(!Timer->Closed, "a closed timer was set");
    Timer->Pending = Time && (Time->dwLowDateTime || Time->dwHighDateTime);
    Timer->Due += Time && !Timer->Pending;
    return WasPending;
}

VOID WINAPI SetThreadpoolTimer(PTP_TIMER Object, PFILETIME Time, DWORD Period, DWORD Window)
{
    SetThreadpoolTimerEx(Object, Time, Period, Window);
}

VOID WINAPI CloseThreadpoolTimer(PTP_TIMER Object)
{
    ++((TIMER *)Object)->Closed;
}

BOOL WINAPI TrySubmitThreadpoolCallback(PTP_SIMPLE_CALLBACK Routine, PVOID Context, PTP_CALLBACK_ENVIRON Environment)
{
    Work[WorkCount].Routine = Routine;
    Work[WorkCount++].Context = Context;
    return TRUE;
}

BOOL WINAPI CallbackMayRunLong(PTP_CALLBACK_INSTANCE Instance) { return TRUE; }

static void RunWork(void)
{
    UINT i;

    for (i = 0; i < WorkCount; ++i)
        Work[i].Routine(NULL, Work[i].Context);
    WorkCount = 0;
}

static void Expire(TIMER *Timer)
{
    CHECK(Timer->Pending, "the timer is not set");
    Timer->Pending = FALSE;
    ++Timer->Due;
}

static void RunTimers(void)
{
    UINT i;

    for (i = 0; i < TimerCount; ++i)
    {
        while (Timers[i].Due)
        {
            --Timers[i].Due;
            CHECK(!BlockOf(Timers[i].Context)->Dead, "a callback of timer %u has a freed animation", i);
            Timers[i].Routine(NULL, Timers[i].Context, (PTP_TIMER)&Timers[i]);
        }
    }
}

static HRESULT WINAPI Flush(void)
{
    ++Frames;
    if (OnFrame)
        OnFrame();
    return S_OK;
}

HMODULE WINAPI LoadLibraryW(PCWSTR Name) { return (HMODULE)1; }
FARPROC WINAPI GetProcAddress(HMODULE Module, PCSTR Name) { return (FARPROC)Flush; }

VOID WINAPI InitializeCriticalSection(CRITICAL_SECTION *Section) { Section->RecursionCount = 0; }
VOID WINAPI DeleteCriticalSection(CRITICAL_SECTION *Section) { CHECK(!Section->RecursionCount, "a lock that is held was deleted"); }
VOID WINAPI EnterCriticalSection(CRITICAL_SECTION *Section) { ++Section->RecursionCount; }
VOID WINAPI LeaveCriticalSection(CRITICAL_SECTION *Section) { --Section->RecursionCount; }
VOID WINAPI AcquireSRWLockExclusive(SRWLOCK *Lock) { CHECK(!Lock->Ptr, "the lock is held"); Lock->Ptr = Lock; }
VOID WINAPI ReleaseSRWLockExclusive(SRWLOCK *Lock) { Lock->Ptr = NULL; }
VOID WINAPI AcquireSRWLockShared(SRWLOCK *Lock) { AcquireSRWLockExclusive(Lock); }
VOID WINAPI ReleaseSRWLockShared(SRWLOCK *Lock) { ReleaseSRWLockExclusive(Lock); }

/* Strings are their characters */
HRESULT WINAPI WindowsCreateString(PCWSTR Source, UINT32 Length, HSTRING *String) { *String = (HSTRING)Source; return S_OK; }
HRESULT WINAPI WindowsCreateStringReference(PCWSTR Source, UINT32 Length, HSTRING_HEADER *Header, HSTRING *String) { *String = (HSTRING)Source; return S_OK; }
HRESULT WINAPI WindowsDuplicateString(HSTRING String, HSTRING *Copy) { *Copy = String; return S_OK; }
HRESULT WINAPI WindowsDeleteString(HSTRING String) { return S_OK; }
PCWSTR WINAPI WindowsGetStringRawBuffer(HSTRING String, UINT32 *Length)
{
    if (Length)
        *Length = String ? wcslen((PCWSTR)String) : 0;
    return String ? (PCWSTR)String : L"";
}

/* Every other object is a fake whose methods succeed without doing anything */
typedef struct _FAKE
{
    void **Methods;
    void *Table[160];
    LONG References;
    FLOAT OffsetX, Opacity;
    UINT Moves, Animations;
    const void *Content;
    void *Inner;
} FAKE;
static UINT Fakes;

static HRESULT WINAPI Fine(void) { return S_OK; }
static ULONG WINAPI FakeAddRef(FAKE *Fake) { return ++Fake->References; }
static ULONG WINAPI FakeRelease(FAKE *Fake)
{
    CHECK(Fake->References > 0, "an interface was released too often");
    if (!--Fake->References)
        --Fakes;
    return Fake->References;
}

static FAKE *Create(void)
{
    FAKE *Fake = calloc(1, sizeof(*Fake));
    UINT i;

    for (i = 0; i < ARRAY_SIZE(Fake->Table); ++i)
        Fake->Table[i] = Fine;
    Fake->Methods = Fake->Table;
    Fake->Table[1] = FakeAddRef;
    Fake->Table[2] = FakeRelease;
    Fake->References = 1;
    ++Fakes;
    return Fake;
}

static HRESULT WINAPI NodeSetOffsetX(FAKE *Node, FLOAT Value) { Node->OffsetX = Value; ++Node->Moves; return S_OK; }
static HRESULT WINAPI NodeSetOffsetXAnimation(FAKE *Node, void *Animation) { ++Node->Animations; return S_OK; }
static HRESULT WINAPI NodeSetContent(FAKE *Node, IUnknown *Content) { Node->Content = Content; return S_OK; }
static HRESULT WINAPI NodeSetOpacity(FAKE *Node, FLOAT Value)
{
    if (!(Value >= 0.0f && Value <= 1.0f))
        return E_INVALIDARG;
    Node->Opacity = Value;
    return S_OK;
}

static HRESULT WINAPI DeviceCreateVisual(void *Device, IDCompositionVisual **Visual)
{
    FAKE *Node = Create();
    IDCompositionVisualVtbl *Methods = (IDCompositionVisualVtbl *)Node->Table;

    Methods->SetOffsetX = (void *)NodeSetOffsetX;
    Methods->SetOffsetXAnimation = (void *)NodeSetOffsetXAnimation;
    Methods->SetOpacity = (void *)NodeSetOpacity;
    Methods->SetContent = (void *)NodeSetContent;
    *Visual = (IDCompositionVisual *)Node;
    return S_OK;
}

static HRESULT WINAPI DeviceCreateOne(void *Device, void **Object) { *Object = Create(); return S_OK; }
static HRESULT WINAPI DeviceCreateTarget(void *Device, HWND Window, BOOL Topmost, void **Object) { *Object = Create(); return S_OK; }

static UINT SurfacesMade;
static HRESULT WINAPI SurfaceBeginDraw(void *Surface, const RECT *Rect, REFIID Iid, void **Texture, POINT *Offset)
{
    *Texture = Create();
    *Offset = (POINT){ 0, 0 };
    return S_OK;
}

static HRESULT WINAPI FactoryCreateSurface(void *Factory, UINT Width, UINT Height, DXGI_FORMAT Format, DXGI_ALPHA_MODE Alpha, void **Surface)
{
    FAKE *Fake = Create();

    ((IDCompositionSurfaceVtbl *)Fake->Table)->BeginDraw = (void *)SurfaceBeginDraw;
    *Surface = Fake;
    ++SurfacesMade;
    return S_OK;
}

static HRESULT WINAPI DeviceCreateSurfaceFactory(void *Device, IUnknown *Renderer, IUnknown **Factory)
{
    FAKE *Fake = Create();

    ((struct IDCompositionSurfaceFactoryVtbl *)Fake->Table)->CreateSurface = (void *)FactoryCreateSurface;
    *Factory = (IUnknown *)Fake;
    return S_OK;
}

HRESULT WINAPI DCompositionCreateDevice3(IUnknown *Renderer, REFIID Iid, void **Device)
{
    FAKE *Fake = Create();
    IDCompositionDesktopDeviceVtbl *Methods = (IDCompositionDesktopDeviceVtbl *)Fake->Table;

    Methods->CreateVisual = (void *)DeviceCreateVisual;
    Methods->CreateAnimation = (void *)DeviceCreateOne;
    Methods->CreateEffectGroup = (void *)DeviceCreateOne;
    Methods->CreateRectangleClip = (void *)DeviceCreateOne;
    Methods->CreateMatrixTransform = (void *)DeviceCreateOne;
    Methods->CreateMatrixTransform3D = (void *)DeviceCreateOne;
    Methods->CreateSurfaceFactory = (void *)DeviceCreateSurfaceFactory;
    Methods->CreateTargetForHwnd = (void *)DeviceCreateTarget;
    *Device = Fake;
    return S_OK;
}

static HRESULT RemovedReason, RendererStatus;
static UINT RenderersMade;
static HRESULT WINAPI RendererGetRemovedReason(ID3D11Device *Renderer) { return ((FAKE *)Renderer)->Inner ? RemovedReason : S_OK; }
static void WINAPI RendererGetContext(ID3D11Device *Renderer, ID3D11DeviceContext **Context) { *Context = (ID3D11DeviceContext *)Create(); }

HRESULT WINAPI D3D11CreateDevice(IDXGIAdapter *Adapter, D3D_DRIVER_TYPE Type, HMODULE Software, UINT Flags, const D3D_FEATURE_LEVEL *Levels,
                                 UINT LevelCount, UINT Version, ID3D11Device **Device, D3D_FEATURE_LEVEL *Level, ID3D11DeviceContext **Context)
{
    FAKE *Fake;

    if (FAILED(RendererStatus))
        return RendererStatus;
    Fake = Create();
    ((ID3D11DeviceVtbl *)Fake->Table)->GetDeviceRemovedReason = RendererGetRemovedReason;
    ((ID3D11DeviceVtbl *)Fake->Table)->GetImmediateContext = RendererGetContext;
    Fake->Inner = RenderersMade++ ? NULL : Fake;
    *Device = (ID3D11Device *)Fake;
    return S_OK;
}

/* The dispatcher queue refuses every routine, which then runs at once */
static HRESULT WINAPI QueueTryEnqueue(IDispatcherQueue *Queue, IDispatcherQueueHandler *Handler, boolean *Queued) { *Queued = FALSE; return S_OK; }
static HRESULT WINAPI StaticsGetQueue(IDispatcherQueueStatics *Statics, IDispatcherQueue **Queue)
{
    FAKE *Fake = Create();

    ((IDispatcherQueueVtbl *)Fake->Table)->TryEnqueue = QueueTryEnqueue;
    *Queue = (IDispatcherQueue *)Fake;
    return S_OK;
}

HRESULT WINAPI RoGetActivationFactory(HSTRING Name, REFIID Iid, void **Factory)
{
    FAKE *Fake = Create();

    ((IDispatcherQueueStaticsVtbl *)Fake->Table)->GetForCurrentThread = StaticsGetQueue;
    *Factory = Fake;
    return S_OK;
}

static RECT Client = { 0, 0, 100, 50 };
static WINEVENTPROC Hook;
static UINT Hooks;
#define WINDOW ((HWND)0x1234)
BOOL WINAPI GetClientRect(HWND Window, RECT *Rect) { CHECK(Window == WINDOW, "window %p", Window); *Rect = Client; return TRUE; }
BOOL WINAPI SetRectEmpty(RECT *Rect) { memset(Rect, 0, sizeof(*Rect)); return TRUE; }
DWORD WINAPI GetWindowThreadProcessId(HWND Window, DWORD *Process) { *Process = 2; return 1; }
HWINEVENTHOOK WINAPI SetWinEventHook(DWORD First, DWORD Last, HMODULE Module, WINEVENTPROC Routine, DWORD Process, DWORD Thread, DWORD Flags)
{
    CHECK(First <= EVENT_OBJECT_LOCATIONCHANGE && Last >= EVENT_OBJECT_LOCATIONCHANGE && Process == 2 && Thread == 1, "another hook");
    Hook = Routine;
    ++Hooks;
    return (HWINEVENTHOOK)0x77;
}
BOOL WINAPI UnhookWinEvent(HWINEVENTHOOK Handle) { --Hooks; return TRUE; }

/* ---------------------------------------------------------------- scenarios ------------------------------------- */

static struct compositor *Begin(void)
{
    struct compositor *Compositor = NULL;

    Live = Fakes = WorkCount = TimerCount = Frames = SurfacesMade = RenderersMade = 0;
    RemovedReason = RendererStatus = S_OK;
    Client = (RECT){ 0, 0, 100, 50 };
    OnFrame = NULL;
    memset(Timers, 0, sizeof(Timers));
    CHECK(SUCCEEDED(compositor_create(&Compositor)), "no compositor");
    Compositor->pending = TRUE;
    return Compositor;
}

static void End(struct compositor *Compositor, const char *Scenario)
{
    RunWork();
    RunTimers();
    CHECK(Compositor->object.ref == 1, "%s: the compositor has %d references", Scenario, (int)Compositor->object.ref);
    ICompositor_Release(&Compositor->ICompositor_iface);
    CHECK(!Live, "%s: %u blocks leaked", Scenario, Live);
    CHECK(!Fakes, "%s: %u interfaces leaked", Scenario, Fakes);
    CHECK(!Hooks, "%s: %u hooks leaked", Scenario, Hooks);
}

static struct visual *Visual(struct compositor *Compositor)
{
    struct visual *Visual = NULL;

    CHECK(SUCCEEDED(visual_create(Compositor, TRUE, &Visual)), "no visual");
    return Visual;
}

static FAKE *Node(struct visual *Visual) { return (FAKE *)Visual->node; }
static void Insert(struct visual *Parent, struct visual *Child)
{
    CHECK(SUCCEEDED(IVisualCollection_InsertAtTop(&Parent->collection.IVisualCollection_iface, &Child->IVisual_iface)), "no child");
}

static struct target *Target(struct compositor *Compositor, struct visual *Root)
{
    IDesktopWindowTarget *Window = NULL;
    struct target *Target;

    CHECK(SUCCEEDED(ICompositorDesktopInterop_CreateDesktopWindowTarget(&Compositor->ICompositorDesktopInterop_iface, WINDOW, FALSE, &Window)),
          "no target");
    Target = CONTAINING_RECORD(Window, struct target, IDesktopWindowTarget_iface);
    CHECK(SUCCEEDED(target_put_Root(&Target->ICompositionTarget_iface, &Root->IVisual_iface)), "no root");
    return Target;
}

static void Express(struct object *Object, PCWSTR Property, PCWSTR Text, struct object *Reference)
{
    struct animation *Animation = animation_create(Object->compositor, VALUE_SCALAR);

    Animation->is_expression = TRUE;
    Animation->expression = (HSTRING)Text;
    CHECK(SUCCEEDED(animation_set_parameter(Animation, (HSTRING)L"it", NULL, Reference)), "no reference");
    CHECK(SUCCEEDED(object_start_animation(Object, (HSTRING)Property, &Animation->ICompositionAnimation_iface)), "no expression");
    object_Release(&Animation->object);
}

static void Animate(struct object *Object, PCWSTR Property, FLOAT From, FLOAT To, BOOL Forever)
{
    struct animation *Animation = animation_create(Object->compositor, VALUE_SCALAR);

    Animation->duration.Duration = TICKS_PER_SECOND;
    Animation->iteration = Forever ? AnimationIterationBehavior_Forever : AnimationIterationBehavior_Count;
    Animation->iteration_count = 1;
    CHECK(SUCCEEDED(animation_insert(Animation, 0.0f, &From, NULL, NULL)), "no first frame");
    CHECK(SUCCEEDED(animation_insert(Animation, 1.0f, &To, NULL, NULL)), "no last frame");
    Animation->keys[1].ease.type = EASE_LINEAR;
    CHECK(SUCCEEDED(object_start_animation(Object, (HSTRING)Property, &Animation->ICompositionAnimation_iface)), "no animation");
    object_Release(&Animation->object);
}

/* The program stops an animation while the callback of its end waits for the lock */
static void TestStopAtEnd(void)
{
    struct compositor *Compositor = Begin();
    struct visual *Root = Visual(Compositor);
    struct batch *Batch = batch_create(Compositor, FALSE, CompositionBatchTypes_Animation);

    Animate(&Root->object, L"Opacity", 0.0f, 1.0f, FALSE);
    CHECK(Batch->running == 1, "%d animations run in the batch", Batch->running);
    CHECK(SUCCEEDED(ICompositionScopedBatch_End(&Batch->ICompositionScopedBatch_iface)), "the batch does not end");
    compositor_commit(Compositor);
    RunWork();
    CHECK(TimerCount == 1, "%u timers", TimerCount);
    Expire(&Timers[0]);
    object_stop_animation(&Root->object, (HSTRING)L"Opacity");
    CHECK(Timers[0].Due == 2, "%u callbacks are due", Timers[0].Due);
    RunTimers();
    CHECK(!Batch->running, "%d animations run in the batch", Batch->running);
    CHECK(Batch->completed, "the batch never completes");
    CHECK(Timers[0].Closed == 1, "the timer was closed %u times", Timers[0].Closed);
    object_Release(&Batch->object);
    object_Release(&Root->object);
    End(Compositor, "stop at the end");
}

/* A stop before the end takes the callback that was due back */
static void TestStopBeforeEnd(void)
{
    struct compositor *Compositor = Begin();
    struct visual *Root = Visual(Compositor);

    Animate(&Root->object, L"Opacity", 0.0f, 1.0f, FALSE);
    compositor_commit(Compositor);
    RunWork();
    object_stop_animation(&Root->object, (HSTRING)L"Opacity");
    CHECK(!Timers[0].Pending && Timers[0].Due == 1, "pending %d, %u callbacks are due", Timers[0].Pending, Timers[0].Due);
    RunTimers();
    CHECK(Timers[0].Closed == 1, "the timer was closed %u times", Timers[0].Closed);
    object_Release(&Root->object);
    End(Compositor, "stop before the end");
}

/* An object that is released goes away although one of its parts has an expression about it */
static void TestReferences(void)
{
    struct compositor *Compositor = Begin();
    struct visual *Parent = Visual(Compositor), *Child = Visual(Compositor);
    struct brush *Brush, *Source, *Grid;
    IInsetClip *Inset;

    Insert(Parent, Child);
    Express(&Child->object, L"Size.X", L"it.Size.X", &Parent->object);
    object_Release(&Child->object);
    object_Release(&Parent->object);
    End(Compositor, "child");

    Compositor = Begin();
    Parent = Visual(Compositor);
    CHECK(SUCCEEDED(ICompositor_CreateInsetClip(&Compositor->ICompositor_iface, &Inset)), "no clip");
    CHECK(SUCCEEDED(IVisual_put_Clip(&Parent->IVisual_iface, &impl_from_IInsetClip(Inset)->ICompositionClip_iface)), "no clip");
    Express(&impl_from_IInsetClip(Inset)->object, L"LeftInset", L"it.Size.X", &Parent->object);
    IInsetClip_Release(Inset);
    object_Release(&Parent->object);
    End(Compositor, "clip");

    Compositor = Begin();
    Parent = Visual(Compositor);
    Brush = brush_create(Compositor, BRUSH_SURFACE);
    CHECK(SUCCEEDED(ISpriteVisual_put_Brush(&Parent->ISpriteVisual_iface, &Brush->ICompositionBrush_iface)), "no brush");
    Express(&Brush->object, L"HorizontalAlignmentRatio", L"it.Opacity", &Parent->object);
    object_Release(&Brush->object);
    object_Release(&Parent->object);
    End(Compositor, "brush");

    Compositor = Begin();
    Parent = Visual(Compositor);
    Grid = brush_create(Compositor, BRUSH_NINE_GRID);
    Source = brush_create(Compositor, BRUSH_SURFACE);
    CHECK(SUCCEEDED(ICompositionNineGridBrush_put_Source(&Grid->ICompositionNineGridBrush_iface, &Source->ICompositionBrush_iface)), "no source");
    CHECK(SUCCEEDED(ISpriteVisual_put_Brush(&Parent->ISpriteVisual_iface, &Grid->ICompositionBrush_iface)), "no brush");
    Express(&Source->object, L"HorizontalAlignmentRatio", L"it.Opacity", &Parent->object);
    object_Release(&Source->object);
    object_Release(&Grid->object);
    object_Release(&Parent->object);
    End(Compositor, "nine-grid source");

    /* The values of a released object stay for the expressions of others */
    Compositor = Begin();
    Parent = Visual(Compositor);
    Child = Visual(Compositor);
    IVisual_put_Size(&Parent->IVisual_iface, (Vector2){ 30.0f, 40.0f });
    Express(&Child->object, L"Size.X", L"it.Size.X * 2", &Parent->object);
    object_Release(&Parent->object);
    compositor_commit(Compositor);
    CHECK(Child->size.X == 60.0f, "the width is %f", Child->size.X);
    object_Release(&Child->object);
    End(Compositor, "values");
}

/* One visual that cannot be shown does not stop the others */
static void TestBadVisual(void)
{
    static const FLOAT Values[][2] = { { 5.0f, 1.0f }, { -1.0f, 0.0f }, { NAN, 0.0f }, { INFINITY, 1.0f }, { 0.5f, 0.5f } };
    struct compositor *Compositor = Begin();
    struct visual *Root = Visual(Compositor), *First = Visual(Compositor), *Second = Visual(Compositor);
    struct target *Window = Target(Compositor, Root);
    struct brush *Brush = brush_create(Compositor, BRUSH_COLOR);
    FLOAT Value;
    UINT i;

    Insert(Root, First);
    Insert(Root, Second);
    for (i = 0; i < ARRAY_SIZE(Values); ++i)
    {
        CHECK(SUCCEEDED(IVisual_put_Opacity(&First->IVisual_iface, Values[i][0])), "opacity %f", Values[i][0]);
        IVisual_put_Offset(&Second->IVisual_iface, (Vector3){ i + 1.0f, 0.0f, 0.0f });
        CHECK(SUCCEEDED(compositor_commit(Compositor)), "opacity %f stops the commit", Values[i][0]);
        CHECK(Node(First)->Opacity == Values[i][1], "opacity %f is shown as %f", Values[i][0], Node(First)->Opacity);
        CHECK(Node(Second)->OffsetX == i + 1.0f, "opacity %f leaves the next visual at %f", Values[i][0], Node(Second)->OffsetX);
        IVisual_get_Opacity(&First->IVisual_iface, &Value);
        CHECK(!memcmp(&Value, &Values[i][0], sizeof(Value)), "opacity %f reads %f", Values[i][0], Value);
    }

    RendererStatus = DXGI_ERROR_UNSUPPORTED;
    IVisual_put_Size(&First->IVisual_iface, (Vector2){ 10.0f, 10.0f });
    ISpriteVisual_put_Brush(&First->ISpriteVisual_iface, &Brush->ICompositionBrush_iface);
    IVisual_put_Offset(&Second->IVisual_iface, (Vector3){ 77.0f, 0.0f, 0.0f });
    CHECK(compositor_commit(Compositor) == DXGI_ERROR_UNSUPPORTED, "the commit hides the failure of a brush");
    CHECK(Node(Second)->OffsetX == 77.0f, "a brush that fails leaves the next visual at %f", Node(Second)->OffsetX);

    object_Release(&Brush->object);
    object_Release(&First->object);
    object_Release(&Second->object);
    object_Release(&Root->object);
    object_Release(&Window->object);
    End(Compositor, "bad visual");
}

/* The tree follows the size of its window */
static void TestResize(void)
{
    struct compositor *Compositor = Begin();
    struct visual *Root = Visual(Compositor), *Child = Visual(Compositor);
    struct target *Window = Target(Compositor, Root);

    Insert(Root, Child);
    IVisual2_put_RelativeSizeAdjustment(&Root->IVisual2_iface, (Vector2){ 1.0f, 1.0f });
    IVisual2_put_RelativeOffsetAdjustment(&Child->IVisual2_iface, (Vector3){ 1.0f, 0.0f, 0.0f });
    compositor_commit(Compositor);
    CHECK(Node(Child)->OffsetX == 100.0f, "the child is at %f", Node(Child)->OffsetX);
    CHECK(Hooks == 1, "%u hooks", Hooks);
    if (Hook && Hooks)
    {
        const UINT Before = Node(Child)->Moves;

        Hook((HWINEVENTHOOK)0x77, EVENT_OBJECT_LOCATIONCHANGE, WINDOW, OBJID_WINDOW, 0, 1, 0);
        CHECK(Node(Child)->Moves == Before, "a window that only moved was arranged again");
        Client.right = 200;
        Hook((HWINEVENTHOOK)0x77, EVENT_OBJECT_LOCATIONCHANGE, WINDOW, OBJID_CURSOR, 0, 1, 0);
        CHECK(Node(Child)->Moves == Before, "the cursor moved the tree");
        Hook((HWINEVENTHOOK)0x77, EVENT_OBJECT_LOCATIONCHANGE, WINDOW, OBJID_WINDOW, 0, 1, 0);
    }
    CHECK(Node(Child)->OffsetX == 200.0f, "the child is at %f", Node(Child)->OffsetX);
    object_Release(&Child->object);
    object_Release(&Root->object);
    object_Release(&Window->object);
    if (Hook)
        Hook((HWINEVENTHOOK)0x77, EVENT_OBJECT_LOCATIONCHANGE, WINDOW, OBJID_WINDOW, 0, 1, 0);
    End(Compositor, "resize");
}

/* A visual whose size or anchor changes stays in its place while an endless animation moves it */
static struct visual *Moving;
static FLOAT Seen[3];

static void MoveOn(void)
{
    Seen[Frames - 1] = Node(Moving)->OffsetX;
    Now += 250;
    if (Frames == ARRAY_SIZE(Seen))
        object_stop_animation(&Moving->object, (HSTRING)L"Offset.X");
}

static void TestMovedAnchor(void)
{
    struct compositor *Compositor = Begin();
    struct target *Window;

    Moving = Visual(Compositor);
    Window = Target(Compositor, Moving);
    Animate(&Moving->object, L"Offset.X", 0.0f, 100.0f, TRUE);
    compositor_commit(Compositor);
    CHECK(Node(Moving)->Animations == 1, "%u animations", Node(Moving)->Animations);
    RunWork();
    Now += 250;
    compositor_commit(Compositor);
    CHECK(Node(Moving)->Animations == 1, "a commit without a change started the animation again");
    IVisual_put_AnchorPoint(&Moving->IVisual_iface, (Vector2){ 1.0f, 0.0f });
    IVisual_put_Size(&Moving->IVisual_iface, (Vector2){ 10.0f, 10.0f });
    compositor_commit(Compositor);
    CHECK(Node(Moving)->OffsetX == 15.0f, "the visual is at %f", Node(Moving)->OffsetX);
    OnFrame = MoveOn;
    RunWork();
    CHECK(Seen[0] == 15.0f && Seen[1] == 40.0f && Seen[2] == 65.0f, "the visual went to %f, %f, %f", Seen[0], Seen[1], Seen[2]);
    OnFrame = NULL;
    RunTimers();
    if (Frames < ARRAY_SIZE(Seen))
        object_stop_animation(&Moving->object, (HSTRING)L"Offset.X");
    object_Release(&Moving->object);
    object_Release(&Window->object);
    End(Compositor, "anchor");
}

/* Colours come back after the graphics device went away */
static void TestLostRenderer(void)
{
    struct compositor *Compositor = Begin();
    struct visual *Root = Visual(Compositor);
    struct target *Window = Target(Compositor, Root);
    struct brush *Brush = brush_create(Compositor, BRUSH_COLOR);
    const void *Content;

    IVisual_put_Size(&Root->IVisual_iface, (Vector2){ 10.0f, 10.0f });
    ISpriteVisual_put_Brush(&Root->ISpriteVisual_iface, &Brush->ICompositionBrush_iface);
    CHECK(SUCCEEDED(compositor_commit(Compositor)), "the first commit failed");
    compositor_commit(Compositor);
    CHECK(RenderersMade == 1 && SurfacesMade == 1, "%u devices, %u surfaces", RenderersMade, SurfacesMade);
    Content = ((FAKE *)Root->pieces[0].inner)->Content;
    RemovedReason = DXGI_ERROR_DEVICE_REMOVED;
    CHECK(SUCCEEDED(compositor_commit(Compositor)), "the commit after the loss failed");
    CHECK(RenderersMade == 2 && SurfacesMade == 2, "%u devices, %u surfaces", RenderersMade, SurfacesMade);
    CHECK(((FAKE *)Root->pieces[0].inner)->Content != Content, "the visual shows the lost surface");
    object_Release(&Brush->object);
    object_Release(&Root->object);
    object_Release(&Window->object);
    End(Compositor, "lost device");
}

int main(void)
{
    TestStopAtEnd();
    TestStopBeforeEnd();
    TestReferences();
    TestBadVisual();
    TestResize();
    TestMovedAnchor();
    TestLostRenderer();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
