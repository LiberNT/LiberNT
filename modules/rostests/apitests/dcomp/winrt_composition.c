/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the Windows.UI.Composition classes behind a CompositorController
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <roapi.h>
#include <winstring.h>

#define WIDL_using_Windows_Foundation
#define WIDL_using_Windows_Foundation_Numerics
#define WIDL_using_Windows_Graphics_DirectX
#define WIDL_using_Windows_UI
#define WIDL_using_Windows_UI_Composition
#define WIDL_using_Windows_UI_Composition_Core
#define WIDL_using_Windows_UI_Composition_Desktop
#include <windows.ui.composition.h>
#include <windows.ui.composition.core.h>
#include <windows.ui.composition.desktop.h>
#include <windows.ui.composition.interop.h>
#include <dispatcherqueue.h>

#define RED RGB(255, 0, 0)
#define GREEN RGB(0, 255, 0)
#define BLUE RGB(0, 0, 255)
#define WHITE RGB(255, 255, 255)
#define BLACK RGB(0, 0, 0)

#define SHOW(expr) do { Result = expr; ok(Result == S_OK, #expr " gave %#lx\n", Result); } while (0)

typedef HRESULT (WINAPI *PRO_ACTIVATE_INSTANCE)(HSTRING Class, IInspectable **Instance);
typedef HRESULT (WINAPI *PRO_INITIALIZE)(RO_INIT_TYPE Type);
typedef HRESULT (WINAPI *PWINDOWS_CREATE_STRING_REFERENCE)(PCWSTR Source, UINT32 Length, HSTRING_HEADER *Header, HSTRING *String);
typedef HRESULT (WINAPI *PDWM_FLUSH)(void);
typedef HRESULT (WINAPI *PCREATE_DISPATCHER_QUEUE_CONTROLLER)(DispatcherQueueOptions Options,
                                                              PDISPATCHERQUEUECONTROLLER *Controller);

static PDWM_FLUSH Flush;
static ICompositorController *Controller;
static ICompositor *Compositor;
static LONG Events;

static HRESULT WINAPI Handler_QueryInterface(ITypedEventHandler_CompositorController_IInspectable *This, REFIID Iid, void **Object)
{
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IAgileObject) ||
        IsEqualGUID(Iid, &IID_ITypedEventHandler_CompositorController_IInspectable))
    {
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Handler_AddRef(ITypedEventHandler_CompositorController_IInspectable *This)
{
    return 2;
}

static ULONG WINAPI Handler_Release(ITypedEventHandler_CompositorController_IInspectable *This)
{
    return 1;
}

static HRESULT WINAPI Handler_Invoke(ITypedEventHandler_CompositorController_IInspectable *This, ICompositorController *Sender, IInspectable *Args)
{
    ok(Sender == Controller, "the sender is %p, not %p\n", Sender, Controller);
    Events++;
    return S_OK;
}

static ITypedEventHandler_CompositorController_IInspectableVtbl HandlerVtbl =
{
    Handler_QueryInterface, Handler_AddRef, Handler_Release, Handler_Invoke
};
static ITypedEventHandler_CompositorController_IInspectable Handler = { &HandlerVtbl };

static HANDLE Done;
static AsyncStatus DoneStatus;
static DWORD DoneThread;

static HRESULT WINAPI Completion_QueryInterface(IAsyncActionCompletedHandler *This, REFIID Iid, void **Object)
{
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IAgileObject) || IsEqualGUID(Iid, &IID_IAsyncActionCompletedHandler))
    {
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Completion_AddRef(IAsyncActionCompletedHandler *This)
{
    return 2;
}

static ULONG WINAPI Completion_Release(IAsyncActionCompletedHandler *This)
{
    return 1;
}

static HRESULT WINAPI Completion_Invoke(IAsyncActionCompletedHandler *This, IAsyncAction *Action, AsyncStatus Status)
{
    DoneStatus = Status;
    DoneThread = GetCurrentThreadId();
    SetEvent(Done);
    return S_OK;
}

static IAsyncActionCompletedHandlerVtbl CompletionVtbl =
{
    Completion_QueryInterface, Completion_AddRef, Completion_Release, Completion_Invoke
};
static IAsyncActionCompletedHandler Completion = { &CompletionVtbl };

static HANDLE BatchDone;
static IInspectable *BatchSender;
static LONG BatchEvents;

static HRESULT WINAPI Batch_QueryInterface(ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs *This, REFIID Iid, void **Object)
{
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IAgileObject) ||
        IsEqualGUID(Iid, &IID_ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs))
    {
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Batch_AddRef(ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs *This)
{
    return 2;
}

static ULONG WINAPI Batch_Release(ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs *This)
{
    return 1;
}

static HRESULT WINAPI Batch_Invoke(ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs *This, IInspectable *Sender,
                                   ICompositionBatchCompletedEventArgs *Args)
{
    BatchSender = Sender;
    InterlockedIncrement(&BatchEvents);
    SetEvent(BatchDone);
    return S_OK;
}

static ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgsVtbl BatchVtbl =
{
    Batch_QueryInterface, Batch_AddRef, Batch_Release, Batch_Invoke
};
static ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs BatchHandler = { &BatchVtbl };

static void PumpUntil(HANDLE Event)
{
    MSG Message;

    while (MsgWaitForMultipleObjects(1, &Event, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
}

static void WaitBatch(void)
{
    PumpUntil(BatchDone);
}

static void Show(void)
{
    HRESULT Result;
    MSG Message;

    SHOW(ICompositorController_Commit(Controller));
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    SHOW(Flush());
    SHOW(Flush());
}

static void Pixel_(int Line, HWND Window, int X, int Y, COLORREF Expected)
{
    POINT Point = { X, Y };
    COLORREF Color;
    HDC Screen;

    ClientToScreen(Window, &Point);
    Screen = GetDC(NULL);
    Color = GetPixel(Screen, Point.x, Point.y);
    ReleaseDC(NULL, Screen);
    ok_(__FILE__, Line)(abs(GetRValue(Color) - GetRValue(Expected)) <= 2 && abs(GetGValue(Color) - GetGValue(Expected)) <= 2 &&
                        abs(GetBValue(Color) - GetBValue(Expected)) <= 2, "(%d, %d) is %06lx, not %06lx\n", X, Y, Color, Expected);
}
#define Pixel(...) Pixel_(__LINE__, __VA_ARGS__)

static ISpriteVisual *Sprite(IVisual **Visual, COLORREF Color, float X, float Y, float Width, float Height)
{
    const struct __x_ABI_CWindows_CUI_CColor Value = { 255, GetRValue(Color), GetGValue(Color), GetBValue(Color) };
    const Vector3 Offset = { X, Y, 0.0f };
    const Vector2 Size = { Width, Height };
    ICompositionColorBrush *ColorBrush;
    ICompositionBrush *Brush;
    ISpriteVisual *Sprite;
    HRESULT Result;

    SHOW(ICompositor_CreateSpriteVisual(Compositor, &Sprite));
    SHOW(ISpriteVisual_QueryInterface(Sprite, &IID_IVisual, (void **)Visual));
    SHOW(ICompositor_CreateColorBrushWithColor(Compositor, Value, &ColorBrush));
    SHOW(ICompositionColorBrush_QueryInterface(ColorBrush, &IID_ICompositionBrush, (void **)&Brush));
    SHOW(ISpriteVisual_put_Brush(Sprite, Brush));
    SHOW(IVisual_put_Offset(*Visual, Offset));
    SHOW(IVisual_put_Size(*Visual, Size));
    ICompositionBrush_Release(Brush);
    ICompositionColorBrush_Release(ColorBrush);
    return Sprite;
}

static IVisualCollection *Children(ISpriteVisual *Sprite)
{
    IContainerVisual *Container;
    IVisualCollection *Collection;
    HRESULT Result;

    SHOW(ISpriteVisual_QueryInterface(Sprite, &IID_IContainerVisual, (void **)&Container));
    SHOW(IContainerVisual_get_Children(Container, &Collection));
    IContainerVisual_Release(Container);
    return Collection;
}

static IDesktopWindowTarget *Target(HWND Window, IVisual *Root)
{
    ICompositorDesktopInterop *Interop;
    IDesktopWindowTarget *Desktop;
    ICompositionTarget *Base;
    HRESULT Result;

    SHOW(ICompositor_QueryInterface(Compositor, &IID_ICompositorDesktopInterop, (void **)&Interop));
    SHOW(ICompositorDesktopInterop_CreateDesktopWindowTarget(Interop, Window, FALSE, &Desktop));
    SHOW(IDesktopWindowTarget_QueryInterface(Desktop, &IID_ICompositionTarget, (void **)&Base));
    SHOW(ICompositionTarget_put_Root(Base, Root));
    ICompositionTarget_Release(Base);
    ICompositorDesktopInterop_Release(Interop);
    return Desktop;
}

static void TestTree(HWND Window)
{
    IVisual *Root, *Child, *Other, *Relative, *Parent;
    ISpriteVisual *RootSprite, *ChildSprite, *OtherSprite, *RelativeSprite;
    IContainerVisual *Container;
    IVisualCollection *Collection, *Nested;
    IDesktopWindowTarget *Desktop;
    ICompositionClip *Clip;
    IInsetClip *Inset;
    IVisual2 *Visual2;
    EventRegistrationToken Token;
    HRESULT Result;
    MSG Message;
    INT32 Count;

    RootSprite = Sprite(&Root, WHITE, 0.0f, 0.0f, 200.0f, 120.0f);
    ChildSprite = Sprite(&Child, RED, 10.0f, 10.0f, 40.0f, 40.0f);
    OtherSprite = Sprite(&Other, GREEN, 30.0f, 30.0f, 40.0f, 40.0f);
    Collection = Children(RootSprite);
    Desktop = Target(Window, Root);
    Show();
    Pixel(Window, 5, 5, WHITE);

    SHOW(ICompositorController_add_CommitNeeded(Controller, &Handler, &Token));
    Events = 0;
    SHOW(IVisualCollection_InsertAtTop(Collection, Child));
    SHOW(IVisualCollection_InsertAtTop(Collection, Other));
    ok(Events == 0, "the event came before the dispatcher queue ran\n");
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    ok(Events == 1, "%ld requests for a commit\n", Events);
    Pixel(Window, 15, 15, WHITE);
    Show();
    Pixel(Window, 9, 9, WHITE);
    Pixel(Window, 10, 10, RED);
    Pixel(Window, 29, 40, RED);
    Pixel(Window, 40, 40, GREEN);
    Pixel(Window, 69, 69, GREEN);
    Pixel(Window, 70, 70, WHITE);
    Events = 0;
    Show();
    ok(Events == 0, "a commit asked for another one\n");
    SHOW(ICompositorController_remove_CommitNeeded(Controller, Token));

    SHOW(IVisualCollection_get_Count(Collection, &Count));
    ok(Count == 2, "%d children\n", Count);
    Result = IVisualCollection_InsertAtTop(Collection, Child);
    ok(Result == E_INVALIDARG, "a visual with a parent gave %#lx\n", Result);
    SHOW(IVisual_get_Parent(Child, &Container));
    SHOW(IContainerVisual_QueryInterface(Container, &IID_IVisual, (void **)&Parent));
    ok(Parent == Root, "the parent is %p, not %p\n", Parent, Root);
    IVisual_Release(Parent);
    IContainerVisual_Release(Container);

    SHOW(IVisualCollection_Remove(Collection, Child));
    SHOW(IVisualCollection_InsertAbove(Collection, Child, Other));
    Show();
    Pixel(Window, 40, 40, RED);
    SHOW(IVisualCollection_Remove(Collection, Child));
    SHOW(IVisualCollection_InsertBelow(Collection, Child, Other));
    Show();
    Pixel(Window, 40, 40, GREEN);

    SHOW(IVisual_put_IsVisible(Other, FALSE));
    Show();
    Pixel(Window, 40, 40, RED);
    Pixel(Window, 60, 60, WHITE);
    SHOW(IVisual_put_IsVisible(Other, TRUE));

    SHOW(IVisual_put_AnchorPoint(Child, ((Vector2){ 0.25f, 0.0f })));
    Show();
    Pixel(Window, 1, 12, RED);
    Pixel(Window, 39, 12, RED);
    Pixel(Window, 41, 12, WHITE);
    SHOW(IVisual_put_AnchorPoint(Child, ((Vector2){ 0.0f, 0.0f })));

    SHOW(ICompositor_CreateInsetClipWithInsets(Compositor, 5.0f, 6.0f, 7.0f, 8.0f, &Inset));
    SHOW(IInsetClip_QueryInterface(Inset, &IID_ICompositionClip, (void **)&Clip));
    SHOW(IVisual_put_Clip(Other, Clip));
    Show();
    Pixel(Window, 34, 60, WHITE);
    Pixel(Window, 35, 60, GREEN);
    Pixel(Window, 62, 60, GREEN);
    Pixel(Window, 63, 60, WHITE);
    Pixel(Window, 60, 35, WHITE);
    Pixel(Window, 60, 36, GREEN);
    Pixel(Window, 60, 61, GREEN);
    Pixel(Window, 60, 62, WHITE);
    SHOW(IInsetClip_put_LeftInset(Inset, 20.0f));
    Show();
    Pixel(Window, 48, 60, WHITE);
    Pixel(Window, 51, 60, GREEN);
    SHOW(IVisual_put_Clip(Other, NULL));
    ICompositionClip_Release(Clip);
    IInsetClip_Release(Inset);

    /* 40 * 0.5 + 4 = 24 wide, 40 * 0.25 + 2 = 12 high, at 40 * 0.5 - 2 = 18 and 40 * 0.25 + 1 = 11 of the parent */
    RelativeSprite = Sprite(&Relative, BLUE, -2.0f, 1.0f, 4.0f, 2.0f);
    SHOW(IVisual_QueryInterface(Relative, &IID_IVisual2, (void **)&Visual2));
    SHOW(IVisual2_put_RelativeSizeAdjustment(Visual2, ((Vector2){ 0.5f, 0.25f })));
    SHOW(IVisual2_put_RelativeOffsetAdjustment(Visual2, ((Vector3){ 0.5f, 0.25f, 0.0f })));
    Nested = Children(OtherSprite);
    SHOW(IVisualCollection_InsertAtBottom(Nested, Relative));
    Show();
    Pixel(Window, 47, 45, GREEN);
    Pixel(Window, 48, 41, BLUE);
    Pixel(Window, 71, 52, BLUE);
    Pixel(Window, 72, 45, WHITE);
    Pixel(Window, 50, 40, GREEN);
    Pixel(Window, 50, 53, GREEN);
    SHOW(IVisual_put_Size(Other, ((Vector2){ 80.0f, 80.0f })));
    Show();
    Pixel(Window, 67, 55, GREEN);
    Pixel(Window, 68, 55, BLUE);
    Pixel(Window, 111, 72, BLUE);
    Pixel(Window, 112, 72, WHITE);

    SHOW(IVisual_put_Scale(Other, ((Vector3){ 0.5f, 0.5f, 1.0f })));
    Show();
    Pixel(Window, 60, 32, GREEN);
    Pixel(Window, 80, 32, WHITE);
    Pixel(Window, 52, 45, BLUE);

    SHOW(IVisualCollection_RemoveAll(Collection));
    SHOW(IVisualCollection_get_Count(Collection, &Count));
    ok(Count == 0, "%d children\n", Count);
    Show();
    Pixel(Window, 15, 15, WHITE);
    Pixel(Window, 60, 60, WHITE);

    IVisual2_Release(Visual2);
    IVisualCollection_Release(Nested);
    IVisual_Release(Relative);
    ISpriteVisual_Release(RelativeSprite);
    IVisualCollection_Release(Collection);
    IVisual_Release(Other);
    ISpriteVisual_Release(OtherSprite);
    IVisual_Release(Child);
    ISpriteVisual_Release(ChildSprite);
    IVisual_Release(Root);
    ISpriteVisual_Release(RootSprite);
    IDesktopWindowTarget_Release(Desktop);
}

static ICompositionSurface *DrawSurface(ID3D11Device *Device, UINT Width, UINT Height, COLORREF Corner, COLORREF Edge, COLORREF Center)
{
    ICompositionDrawingSurfaceInterop *SurfaceInterop;
    ICompositionDrawingSurface *Drawing;
    ICompositionGraphicsDevice *Graphics;
    ICompositorInterop *Interop;
    ID3D11DeviceContext *Context;
    ID3D11Texture2D *Texture;
    ICompositionSurface *Surface;
    DWORD Pixels[24 * 24];
    COLORREF Color;
    HRESULT Result;
    BOOL EdgeX, EdgeY;
    POINT Offset;
    D3D11_BOX Box;
    Size Reported;
    UINT x, y;

    for (y = 0; y < Height; y++)
    {
        for (x = 0; x < Width; x++)
        {
            EdgeX = x < 4 || x >= Width - 4;
            EdgeY = y < 4 || y >= Height - 4;
            Color = EdgeX && EdgeY ? Corner : EdgeX || EdgeY ? Edge : Center;
            Pixels[y * Width + x] = 0xff000000 | GetRValue(Color) << 16 | GetGValue(Color) << 8 | GetBValue(Color);
        }
    }

    SHOW(ICompositor_QueryInterface(Compositor, &IID_ICompositorInterop, (void **)&Interop));
    SHOW(ICompositorInterop_CreateGraphicsDevice(Interop, (IUnknown *)Device, &Graphics));
    SHOW(ICompositionGraphicsDevice_CreateDrawingSurface(Graphics, ((Size){ 1.0f, 1.0f }), DirectXPixelFormat_B8G8R8A8UIntNormalized,
                                                         DirectXAlphaMode_Premultiplied, &Drawing));
    SHOW(ICompositionDrawingSurface_QueryInterface(Drawing, &IID_ICompositionDrawingSurfaceInterop, (void **)&SurfaceInterop));
    SHOW(ICompositionDrawingSurfaceInterop_Resize(SurfaceInterop, ((SIZE){ Width, Height })));
    SHOW(ICompositionDrawingSurface_get_Size(Drawing, &Reported));
    ok(Reported.Width == Width && Reported.Height == Height, "the surface is %fx%f\n", Reported.Width, Reported.Height);
    SHOW(ICompositionDrawingSurfaceInterop_BeginDraw(SurfaceInterop, NULL, &IID_ID3D11Texture2D, (void **)&Texture, &Offset));
    Box.left = Offset.x;
    Box.top = Offset.y;
    Box.front = 0;
    Box.right = Offset.x + Width;
    Box.bottom = Offset.y + Height;
    Box.back = 1;
    ID3D11Device_GetImmediateContext(Device, &Context);
    ID3D11DeviceContext_UpdateSubresource(Context, (ID3D11Resource *)Texture, 0, &Box, Pixels, Width * sizeof(DWORD), 0);
    ID3D11DeviceContext_Release(Context);
    ID3D11Texture2D_Release(Texture);
    SHOW(ICompositionDrawingSurfaceInterop_EndDraw(SurfaceInterop));
    SHOW(ICompositionDrawingSurface_QueryInterface(Drawing, &IID_ICompositionSurface, (void **)&Surface));
    ICompositionDrawingSurfaceInterop_Release(SurfaceInterop);
    ICompositionDrawingSurface_Release(Drawing);
    ICompositionGraphicsDevice_Release(Graphics);
    ICompositorInterop_Release(Interop);
    return Surface;
}

static void TestBrushes(HWND Window, ID3D11Device *Device)
{
    ISpriteVisual *RootSprite, *ChildSprite;
    ICompositionNineGridBrush *NineGrid;
    ICompositionSurfaceBrush *SurfaceBrush;
    ICompositionBrush *Brush, *GridBrush;
    ICompositionSurface *Surface;
    IVisualCollection *Collection;
    IDesktopWindowTarget *Desktop;
    CompositionStretch Stretch;
    ICompositor2 *Compositor2;
    IVisual *Root, *Child;
    HRESULT Result;
    float Ratio;

    RootSprite = Sprite(&Root, WHITE, 0.0f, 0.0f, 200.0f, 120.0f);
    ChildSprite = Sprite(&Child, BLACK, 20.0f, 10.0f, 96.0f, 48.0f);
    Collection = Children(RootSprite);
    SHOW(IVisualCollection_InsertAtTop(Collection, Child));
    Desktop = Target(Window, Root);

    Surface = DrawSurface(Device, 24, 24, RED, GREEN, BLUE);
    SHOW(ICompositor_CreateSurfaceBrush(Compositor, &SurfaceBrush));
    SHOW(ICompositionSurfaceBrush_get_Stretch(SurfaceBrush, &Stretch));
    ok(Stretch == CompositionStretch_Uniform, "the stretch is %d\n", Stretch);
    SHOW(ICompositionSurfaceBrush_get_HorizontalAlignmentRatio(SurfaceBrush, &Ratio));
    ok(Ratio == 0.5f, "the horizontal ratio is %f\n", Ratio);
    SHOW(ICompositionSurfaceBrush_QueryInterface(SurfaceBrush, &IID_ICompositionBrush, (void **)&Brush));
    SHOW(ISpriteVisual_put_Brush(ChildSprite, Brush));
    Show();
    Pixel(Window, 68, 34, WHITE);
    SHOW(ICompositionSurfaceBrush_put_Surface(SurfaceBrush, Surface));

    /* Uniform: 48x48 in the middle, from 44 to 92 */
    Show();
    Pixel(Window, 42, 34, WHITE);
    Pixel(Window, 46, 12, RED);
    Pixel(Window, 68, 12, GREEN);
    Pixel(Window, 68, 34, BLUE);
    Pixel(Window, 94, 34, WHITE);

    SHOW(ICompositionSurfaceBrush_put_HorizontalAlignmentRatio(SurfaceBrush, 0.0f));
    Show();
    Pixel(Window, 22, 12, RED);
    Pixel(Window, 44, 34, BLUE);
    Pixel(Window, 70, 34, WHITE);

    SHOW(ICompositionSurfaceBrush_put_Stretch(SurfaceBrush, CompositionStretch_Fill));
    Show();
    Pixel(Window, 22, 12, RED);
    Pixel(Window, 68, 34, BLUE);
    Pixel(Window, 113, 55, RED);
    Pixel(Window, 113, 34, GREEN);

    /* None: 24x24 at the left, half way down, from 22 to 46 */
    SHOW(ICompositionSurfaceBrush_put_Stretch(SurfaceBrush, CompositionStretch_None));
    Show();
    Pixel(Window, 21, 20, WHITE);
    Pixel(Window, 21, 23, RED);
    Pixel(Window, 32, 34, BLUE);
    Pixel(Window, 43, 45, RED);
    Pixel(Window, 45, 34, WHITE);

    /* UniformToFill: 96x96, the middle 48 rows remain */
    SHOW(ICompositionSurfaceBrush_put_Stretch(SurfaceBrush, CompositionStretch_UniformToFill));
    Show();
    Pixel(Window, 22, 12, GREEN);
    Pixel(Window, 68, 12, BLUE);
    Pixel(Window, 68, 8, WHITE);
    Pixel(Window, 68, 60, WHITE);

    SHOW(ICompositor_QueryInterface(Compositor, &IID_ICompositor2, (void **)&Compositor2));
    SHOW(ICompositor2_CreateNineGridBrush(Compositor2, &NineGrid));
    SHOW(ICompositionNineGridBrush_SetInsets(NineGrid, 4.0f));
    SHOW(ICompositionNineGridBrush_put_Source(NineGrid, Brush));
    SHOW(ICompositionSurfaceBrush_put_Stretch(SurfaceBrush, CompositionStretch_Fill));
    SHOW(ICompositionNineGridBrush_QueryInterface(NineGrid, &IID_ICompositionBrush, (void **)&GridBrush));
    SHOW(ISpriteVisual_put_Brush(ChildSprite, GridBrush));
    Show();
    Pixel(Window, 21, 11, RED);
    Pixel(Window, 22, 34, GREEN);
    Pixel(Window, 28, 11, GREEN);
    Pixel(Window, 28, 16, BLUE);
    Pixel(Window, 68, 34, BLUE);
    Pixel(Window, 108, 51, BLUE);
    Pixel(Window, 114, 56, RED);
    Pixel(Window, 114, 34, GREEN);

    SHOW(ICompositionNineGridBrush_put_IsCenterHollow(NineGrid, TRUE));
    SHOW(ICompositionNineGridBrush_SetInsetScales(NineGrid, 2.0f));
    Show();
    Pixel(Window, 26, 16, RED);
    Pixel(Window, 26, 34, GREEN);
    Pixel(Window, 30, 20, WHITE);
    Pixel(Window, 68, 34, WHITE);

    SHOW(ISpriteVisual_put_Brush(ChildSprite, NULL));
    Show();
    Pixel(Window, 21, 11, WHITE);

    ICompositionBrush_Release(GridBrush);
    ICompositionNineGridBrush_Release(NineGrid);
    ICompositor2_Release(Compositor2);
    ICompositionBrush_Release(Brush);
    ICompositionSurfaceBrush_Release(SurfaceBrush);
    ICompositionSurface_Release(Surface);
    IVisualCollection_Release(Collection);
    IVisual_Release(Child);
    ISpriteVisual_Release(ChildSprite);
    IVisual_Release(Root);
    ISpriteVisual_Release(RootSprite);
    IDesktopWindowTarget_Release(Desktop);
}

static void TestCompletion(void)
{
    IAsyncAction *Action = NULL;
    AsyncStatus Status;
    IAsyncInfo *Info;
    HRESULT Result;

    Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    SHOW(ICompositorController_Commit(Controller));
    SHOW(ICompositorController_EnsurePreviousCommitCompletedAsync(Controller, &Action));
    if (Action)
    {
        SHOW(IAsyncAction_put_Completed(Action, &Completion));
        PumpUntil(Done);
        ok(DoneThread == GetCurrentThreadId(), "the handler ran on another thread\n");
        ok(DoneStatus == Completed, "the handler got status %d\n", DoneStatus);
        SHOW(IAsyncAction_GetResults(Action));
        SHOW(IAsyncAction_QueryInterface(Action, &IID_IAsyncInfo, (void **)&Info));
        SHOW(IAsyncInfo_get_Status(Info, &Status));
        ok(Status == Completed, "the status is %d\n", Status);
        SHOW(IAsyncInfo_Close(Info));
        IAsyncInfo_Release(Info);
        IAsyncAction_Release(Action);
    }
    CloseHandle(Done);
}

static void TestChildWindow(HWND Window)
{
    ISpriteVisual *RootSprite;
    IDesktopWindowTarget *Desktop;
    IVisual *Root;
    IVisual2 *Visual2;
    HRESULT Result;
    HWND Child;

    Child = CreateWindowExW(0, L"static", NULL, WS_CHILD | WS_VISIBLE, 50, 20, 60, 30, Window, NULL, NULL, NULL);
    ok(Child != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    RootSprite = Sprite(&Root, BLUE, 0.0f, 0.0f, 0.0f, 0.0f);
    SHOW(IVisual_QueryInterface(Root, &IID_IVisual2, (void **)&Visual2));
    SHOW(IVisual2_put_RelativeSizeAdjustment(Visual2, ((Vector2){ 1.0f, 1.0f })));
    Desktop = Target(Child, Root);
    Show();
    Pixel(Window, 50, 20, BLUE);
    Pixel(Window, 109, 49, BLUE);
    ok(GetPixel(GetDC(NULL), 100 + 111, 100 + 30) != BLUE, "the child paints outside its window\n");
    IVisual2_Release(Visual2);
    IVisual_Release(Root);
    ISpriteVisual_Release(RootSprite);
    IDesktopWindowTarget_Release(Desktop);
    DestroyWindow(Child);
}

static HSTRING Name(PCWSTR Text)
{
    static HRESULT (WINAPI *Create)(PCWSTR Source, UINT32 Length, HSTRING *String);
    HSTRING String = NULL;

    if (!Create)
        Create = (PVOID)GetProcAddress(GetModuleHandleW(L"combase.dll"), "WindowsCreateString");
    Create(Text, (UINT32)wcslen(Text), &String);
    return String;
}

static void Drop(HSTRING String)
{
    static HRESULT (WINAPI *Delete)(HSTRING String);

    if (!Delete)
        Delete = (PVOID)GetProcAddress(GetModuleHandleW(L"combase.dll"), "WindowsDeleteString");
    Delete(String);
}

static HRESULT Start(IVisual *Visual, PCWSTR Property, IUnknown *Animation)
{
    ICompositionAnimation *Base;
    ICompositionObject *Object;
    HSTRING String = Name(Property);
    HRESULT Result;

    SHOW(IVisual_QueryInterface(Visual, &IID_ICompositionObject, (void **)&Object));
    SHOW(IUnknown_QueryInterface(Animation, &IID_ICompositionAnimation, (void **)&Base));
    Result = ICompositionObject_StartAnimation(Object, String, Base);
    ICompositionAnimation_Release(Base);
    ICompositionObject_Release(Object);
    Drop(String);
    return Result;
}

static HRESULT Stop(IVisual *Visual, PCWSTR Property)
{
    ICompositionObject *Object;
    HSTRING String = Name(Property);
    HRESULT Result;

    SHOW(IVisual_QueryInterface(Visual, &IID_ICompositionObject, (void **)&Object));
    Result = ICompositionObject_StopAnimation(Object, String);
    ICompositionObject_Release(Object);
    Drop(String);
    return Result;
}

static IScalarKeyFrameAnimation *Scalar(float From, float To, INT32 Milliseconds, INT32 Iterations, ICompositionEasingFunction *Easing)
{
    const TimeSpan Duration = { (INT64)Milliseconds * 10000 };
    IScalarKeyFrameAnimation *Animation;
    IKeyFrameAnimation *Frames;
    HRESULT Result;
    INT32 Count = -1;

    SHOW(ICompositor_CreateScalarKeyFrameAnimation(Compositor, &Animation));
    SHOW(IScalarKeyFrameAnimation_InsertKeyFrame(Animation, 0.0f, From));
    if (Easing)
        SHOW(IScalarKeyFrameAnimation_InsertKeyFrameWithEasingFunction(Animation, 1.0f, To, Easing));
    else
        SHOW(IScalarKeyFrameAnimation_InsertKeyFrame(Animation, 1.0f, To));
    SHOW(IScalarKeyFrameAnimation_QueryInterface(Animation, &IID_IKeyFrameAnimation, (void **)&Frames));
    SHOW(IKeyFrameAnimation_get_KeyFrameCount(Frames, &Count));
    ok(Count == 2, "there are %d key frames\n", Count);
    SHOW(IKeyFrameAnimation_put_Duration(Frames, Duration));
    if (Iterations)
        SHOW(IKeyFrameAnimation_put_IterationCount(Frames, Iterations));
    else
        SHOW(IKeyFrameAnimation_put_IterationBehavior(Frames, AnimationIterationBehavior_Forever));
    IKeyFrameAnimation_Release(Frames);
    return Animation;
}

static ICompositionScopedBatch *Batch(void)
{
    ICompositionScopedBatch *Batch = NULL;
    EventRegistrationToken Token;
    HRESULT Result;

    SHOW(ICompositor_CreateScopedBatch(Compositor, CompositionBatchTypes_Animation, &Batch));
    if (Batch)
        SHOW(ICompositionScopedBatch_add_Completed(Batch, &BatchHandler, &Token));
    BatchEvents = 0;
    return Batch;
}

static void Settle(ICompositionScopedBatch *Batch)
{
    IInspectable *Sender;
    HRESULT Result;

    ok(BatchEvents == 0, "%ld events came before the commit\n", BatchEvents);
    SHOW(ICompositorController_Commit(Controller));
    WaitBatch();
    SHOW(ICompositionScopedBatch_QueryInterface(Batch, &IID_IInspectable, (void **)&Sender));
    ok(BatchSender == Sender, "the sender is %p, not %p\n", BatchSender, Sender);
    ok(BatchEvents == 1, "%ld events came\n", BatchEvents);
    IInspectable_Release(Sender);
    ICompositionScopedBatch_Release(Batch);
}

static void Finish(ICompositionScopedBatch *Batch)
{
    HRESULT Result;

    SHOW(ICompositionScopedBatch_End(Batch));
    Settle(Batch);
}

static void State_(int Line, ICompositionScopedBatch *Batch, boolean Active, boolean Ended)
{
    boolean Value = 2;
    HRESULT Result;

    SHOW(ICompositionScopedBatch_get_IsActive(Batch, &Value));
    ok_(__FILE__, Line)(Value == Active, "IsActive is %d\n", Value);
    SHOW(ICompositionScopedBatch_get_IsEnded(Batch, &Value));
    ok_(__FILE__, Line)(Value == Ended, "IsEnded is %d\n", Value);
}
#define State(...) State_(__LINE__, __VA_ARGS__)

static BOOL TestBatches(void)
{
    ICompositionScopedBatch *Scoped;
    ICompositionCommitBatch *Commit = NULL;
    EventRegistrationToken Token;
    boolean Value;
    HRESULT Result;

    if (!(Scoped = Batch()))
        return FALSE;
    State(Scoped, TRUE, FALSE);
    SHOW(ICompositionScopedBatch_Suspend(Scoped));
    State(Scoped, FALSE, FALSE);
    SHOW(ICompositionScopedBatch_Resume(Scoped));
    State(Scoped, TRUE, FALSE);
    SHOW(ICompositionScopedBatch_End(Scoped));
    State(Scoped, FALSE, TRUE);
    ok(FAILED(ICompositionScopedBatch_Suspend(Scoped)), "an ended batch was suspended\n");
    ok(FAILED(ICompositionScopedBatch_Resume(Scoped)), "an ended batch was resumed\n");
    State(Scoped, FALSE, TRUE);
    Result = ICompositionScopedBatch_End(Scoped);
    ok(Result == E_ILLEGAL_METHOD_CALL, "the second end of a batch gave %#lx\n", Result);
    Settle(Scoped);

    SHOW(ICompositor_GetCommitBatch(Compositor, CompositionBatchTypes_Animation, &Commit));
    if (!Commit)
        return FALSE;
    SHOW(ICompositionCommitBatch_get_IsActive(Commit, &Value));
    ok(Value == TRUE, "the commit batch is not active\n");
    SHOW(ICompositionCommitBatch_get_IsEnded(Commit, &Value));
    ok(Value == FALSE, "the commit batch has ended\n");
    SHOW(ICompositionCommitBatch_add_Completed(Commit, &BatchHandler, &Token));
    SHOW(ICompositionCommitBatch_remove_Completed(Commit, Token));
    SHOW(ICompositorController_Commit(Controller));
    SHOW(ICompositionCommitBatch_get_IsActive(Commit, &Value));
    ok(Value == FALSE, "the commit batch is still active\n");
    SHOW(ICompositionCommitBatch_get_IsEnded(Commit, &Value));
    ok(Value == TRUE, "the commit batch has not ended\n");
    ICompositionCommitBatch_Release(Commit);
    return TRUE;
}

static void TestAnimations(HWND Window)
{
    const TimeSpan Short = { 200000 };
    ICompositionScopedBatch *Scoped;
    ICompositionCommitBatch *Commit;
    ICompositionEasingFunction *Easing;
    ICubicBezierEasingFunction *Bezier;
    IScalarKeyFrameAnimation *Animation;
    IVector3KeyFrameAnimation *Vector;
    IVector2KeyFrameAnimation *Pair;
    ILinearEasingFunction *Linear;
    IStepEasingFunction *Steps;
    ICompositor2 *Second;
    boolean Single;
    INT32 Count;
    IKeyFrameAnimation *Frames;
    EventRegistrationToken Token;
    IVisualCollection *Collection;
    ISpriteVisual *RootSprite, *Moving;
    IDesktopWindowTarget *Desktop;
    IVisual *Root, *Box;
    IInsetClip *Clip;
    ICompositionClip *BaseClip;
    ICompositionObject *Object;
    ICompositionAnimation *Base;
    Vector2 Point;
    HSTRING String;
    HRESULT Result;
    HWND Child;

    Child = CreateWindowExW(0, L"static", NULL, WS_CHILD | WS_VISIBLE, 0, 0, 200, 120, Window, NULL, NULL, NULL);
    RootSprite = Sprite(&Root, WHITE, 0.0f, 0.0f, 200.0f, 120.0f);
    Moving = Sprite(&Box, RED, 0.0f, 0.0f, 20.0f, 20.0f);
    Collection = Children(RootSprite);
    SHOW(IVisualCollection_InsertAtTop(Collection, Box));
    Desktop = Target(Child, Root);
    Show();
    Pixel(Child, 10, 10, RED);

    SHOW(ICompositor_CreateScalarKeyFrameAnimation(Compositor, &Animation));
    SHOW(Start(Box, L"Offset.X", (IUnknown *)Animation));
    ok(FAILED(IScalarKeyFrameAnimation_InsertKeyFrame(Animation, 1.5f, 1.0f)), "the key 1.5 was taken\n");
    ok(FAILED(IScalarKeyFrameAnimation_InsertKeyFrame(Animation, -0.5f, 1.0f)), "the key -0.5 was taken\n");
    SHOW(IScalarKeyFrameAnimation_InsertKeyFrame(Animation, 1.0f, 1.0f));
    ok(FAILED(Start(Box, L"NoSuchProperty", (IUnknown *)Animation)), "an unknown property was animated\n");
    ok(FAILED(Start(Box, L"Offset", (IUnknown *)Animation)), "a vector took a scalar animation\n");
    IScalarKeyFrameAnimation_Release(Animation);

    /* One pass */
    Scoped = Batch();
    Animation = Scalar(0.0f, 100.0f, 50, 1, NULL);
    SHOW(Start(Box, L"Offset.X", (IUnknown *)Animation));
    IScalarKeyFrameAnimation_Release(Animation);
    Finish(Scoped);
    Pixel(Child, 10, 10, WHITE);
    Pixel(Child, 98, 10, WHITE);
    Pixel(Child, 101, 10, RED);
    Pixel(Child, 119, 10, RED);
    Pixel(Child, 121, 10, WHITE);
    Show();
    Pixel(Child, 101, 10, RED);

    /* Two passes end on the last key frame, not on the first */
    Scoped = Batch();
    Animation = Scalar(0.0f, 60.0f, 40, 2, NULL);
    SHOW(Start(Box, L"Offset.X", (IUnknown *)Animation));
    IScalarKeyFrameAnimation_Release(Animation);
    Finish(Scoped);
    Pixel(Child, 10, 10, WHITE);
    Pixel(Child, 70, 10, RED);

    /* The easing functions */
    SHOW(ICompositor_CreateCubicBezierEasingFunction(Compositor, ((Vector2){ 0.1f, 0.9f }), ((Vector2){ 0.2f, 1.0f }), &Bezier));
    SHOW(ICubicBezierEasingFunction_get_ControlPoint1(Bezier, &Point));
    ok(Point.X == 0.1f && Point.Y == 0.9f, "the first point is (%f, %f)\n", Point.X, Point.Y);
    SHOW(ICubicBezierEasingFunction_get_ControlPoint2(Bezier, &Point));
    ok(Point.X == 0.2f && Point.Y == 1.0f, "the second point is (%f, %f)\n", Point.X, Point.Y);
    SHOW(ICubicBezierEasingFunction_QueryInterface(Bezier, &IID_ICompositionEasingFunction, (void **)&Easing));
    Scoped = Batch();
    Animation = Scalar(0.0f, 40.0f, 50, 1, Easing);
    SHOW(Start(Box, L"Offset.Y", (IUnknown *)Animation));
    IScalarKeyFrameAnimation_Release(Animation);
    Finish(Scoped);
    Pixel(Child, 70, 10, WHITE);
    Pixel(Child, 70, 41, RED);
    Pixel(Child, 70, 58, RED);
    ICompositionEasingFunction_Release(Easing);
    ICubicBezierEasingFunction_Release(Bezier);

    SHOW(ICompositor_CreateLinearEasingFunction(Compositor, &Linear));
    SHOW(ILinearEasingFunction_QueryInterface(Linear, &IID_ICompositionEasingFunction, (void **)&Easing));
    SHOW(ICompositor_CreateVector3KeyFrameAnimation(Compositor, &Vector));
    SHOW(IVector3KeyFrameAnimation_InsertKeyFrame(Vector, 0.0f, ((Vector3){ 0.0f, 0.0f, 0.0f })));
    SHOW(IVector3KeyFrameAnimation_InsertKeyFrameWithEasingFunction(Vector, 1.0f, ((Vector3){ 100.0f, 50.0f, 0.0f }), Easing));
    SHOW(IVector3KeyFrameAnimation_QueryInterface(Vector, &IID_IKeyFrameAnimation, (void **)&Frames));
    SHOW(IKeyFrameAnimation_put_Duration(Frames, Short));
    SHOW(IKeyFrameAnimation_put_DelayTime(Frames, Short));
    Scoped = Batch();
    SHOW(Start(Box, L"Offset", (IUnknown *)Vector));
    Finish(Scoped);
    Pixel(Child, 70, 50, WHITE);
    Pixel(Child, 110, 60, RED);
    IKeyFrameAnimation_Release(Frames);
    IVector3KeyFrameAnimation_Release(Vector);
    ICompositionEasingFunction_Release(Easing);
    ILinearEasingFunction_Release(Linear);

    /* Five steps from start to end */
    SHOW(ICompositor_QueryInterface(Compositor, &IID_ICompositor2, (void **)&Second));
    SHOW(ICompositor2_CreateStepEasingFunctionWithStepCount(Second, 5, &Steps));
    SHOW(IStepEasingFunction_get_StepCount(Steps, &Count));
    ok(Count == 5, "there are %d steps\n", Count);
    SHOW(IStepEasingFunction_put_IsFinalStepSingleFrame(Steps, TRUE));
    SHOW(IStepEasingFunction_get_IsFinalStepSingleFrame(Steps, &Single));
    ok(Single == TRUE, "the final step is not a single frame\n");
    SHOW(IStepEasingFunction_QueryInterface(Steps, &IID_ICompositionEasingFunction, (void **)&Easing));
    Scoped = Batch();
    Animation = Scalar(0.0f, 100.0f, 50, 1, Easing);
    SHOW(Start(Box, L"Offset.X", (IUnknown *)Animation));
    IScalarKeyFrameAnimation_Release(Animation);
    Finish(Scoped);
    Pixel(Child, 98, 60, WHITE);
    Pixel(Child, 110, 60, RED);
    Animation = Scalar(20.0f, 100.0f, 1000000000, 1, Easing);
    SHOW(Start(Box, L"Offset.X", (IUnknown *)Animation));
    Show();
    Pixel(Child, 30, 60, RED);
    Pixel(Child, 42, 60, WHITE);
    IScalarKeyFrameAnimation_Release(Animation);
    ICompositionEasingFunction_Release(Easing);
    IStepEasingFunction_Release(Steps);
    ICompositor2_Release(Second);

    /* An endless animation does not hold the batch, and setting the property disconnects it */
    Animation = Scalar(20.0f, 20.0f, 1000, 0, NULL);
    SHOW(Start(Box, L"Offset.X", (IUnknown *)Animation));
    Show();
    Pixel(Child, 30, 60, RED);
    Pixel(Child, 110, 60, WHITE);
    SHOW(IVisual_put_Offset(Box, ((Vector3){ 150.0f, 0.0f, 0.0f })));
    Show();
    Pixel(Child, 30, 60, WHITE);
    Pixel(Child, 160, 10, RED);
    SHOW(Start(Box, L"Offset.X", (IUnknown *)Animation));
    Show();
    Pixel(Child, 30, 10, RED);
    SHOW(Stop(Box, L"Offset.X"));
    Show();
    Pixel(Child, 30, 10, RED);
    IScalarKeyFrameAnimation_Release(Animation);

    /* A batch completes when its animation is disconnected */
    Scoped = Batch();
    Animation = Scalar(0.0f, 100.0f, 1000000000, 1, NULL);
    SHOW(Start(Box, L"Offset.X", (IUnknown *)Animation));
    IScalarKeyFrameAnimation_Release(Animation);
    SHOW(ICompositionScopedBatch_End(Scoped));
    SHOW(ICompositorController_Commit(Controller));
    SHOW(IVisual_put_Offset(Box, ((Vector3){ 0.0f, 0.0f, 0.0f })));
    Show();
    WaitBatch();
    ok(BatchEvents == 1, "%ld events came\n", BatchEvents);
    ICompositionScopedBatch_Release(Scoped);
    Pixel(Child, 10, 10, RED);

    /* Opacity */
    Scoped = Batch();
    Animation = Scalar(0.0f, 0.5f, 50, 1, NULL);
    SHOW(Start(Box, L"Opacity", (IUnknown *)Animation));
    IScalarKeyFrameAnimation_Release(Animation);
    Finish(Scoped);
    Pixel(Child, 10, 10, RGB(255, 127, 127));
    SHOW(IVisual_put_Opacity(Box, 1.0f));

    /* Scale around a center */
    SHOW(IVisual_put_Offset(Box, ((Vector3){ 40.0f, 40.0f, 0.0f })));
    SHOW(IVisual_put_CenterPoint(Box, ((Vector3){ 10.0f, 10.0f, 0.0f })));
    SHOW(ICompositor_CreateVector3KeyFrameAnimation(Compositor, &Vector));
    SHOW(IVector3KeyFrameAnimation_InsertKeyFrame(Vector, 0.0f, ((Vector3){ 1.0f, 1.0f, 1.0f })));
    SHOW(IVector3KeyFrameAnimation_InsertKeyFrame(Vector, 1.0f, ((Vector3){ 2.0f, 3.0f, 1.0f })));
    SHOW(IVector3KeyFrameAnimation_QueryInterface(Vector, &IID_IKeyFrameAnimation, (void **)&Frames));
    SHOW(IKeyFrameAnimation_put_Duration(Frames, Short));
    Scoped = Batch();
    SHOW(Start(Box, L"Scale", (IUnknown *)Vector));
    Finish(Scoped);
    Pixel(Child, 31, 21, RED);
    Pixel(Child, 28, 50, WHITE);
    Pixel(Child, 50, 18, WHITE);
    Pixel(Child, 68, 78, RED);
    Pixel(Child, 72, 50, WHITE);
    Pixel(Child, 50, 82, WHITE);
    Show();
    Pixel(Child, 31, 21, RED);
    Pixel(Child, 72, 50, WHITE);
    IKeyFrameAnimation_Release(Frames);
    IVector3KeyFrameAnimation_Release(Vector);
    SHOW(IVisual_put_Scale(Box, ((Vector3){ 1.0f, 1.0f, 1.0f })));
    SHOW(IVisual_put_Offset(Box, ((Vector3){ 0.0f, 0.0f, 0.0f })));

    /* Size */
    SHOW(ICompositor_CreateVector2KeyFrameAnimation(Compositor, &Pair));
    SHOW(IVector2KeyFrameAnimation_InsertKeyFrame(Pair, 0.0f, ((Vector2){ 20.0f, 20.0f })));
    SHOW(IVector2KeyFrameAnimation_InsertKeyFrame(Pair, 1.0f, ((Vector2){ 80.0f, 40.0f })));
    SHOW(IVector2KeyFrameAnimation_QueryInterface(Pair, &IID_IKeyFrameAnimation, (void **)&Frames));
    SHOW(IKeyFrameAnimation_put_Duration(Frames, Short));
    Scoped = Batch();
    SHOW(Start(Box, L"Size", (IUnknown *)Pair));
    Finish(Scoped);
    Pixel(Child, 78, 38, RED);
    Pixel(Child, 82, 10, WHITE);
    Pixel(Child, 10, 42, WHITE);
    IKeyFrameAnimation_Release(Frames);
    IVector2KeyFrameAnimation_Release(Pair);

    /* A clip, inside a commit batch */
    SHOW(ICompositor_CreateInsetClip(Compositor, &Clip));
    SHOW(IInsetClip_QueryInterface(Clip, &IID_ICompositionClip, (void **)&BaseClip));
    SHOW(IVisual_put_Clip(Box, BaseClip));
    SHOW(IInsetClip_QueryInterface(Clip, &IID_ICompositionObject, (void **)&Object));
    Show();
    Pixel(Child, 5, 10, RED);
    Animation = Scalar(0.0f, 30.0f, 50, 1, NULL);
    SHOW(IScalarKeyFrameAnimation_QueryInterface(Animation, &IID_ICompositionAnimation, (void **)&Base));
    String = Name(L"LeftInset");
    SHOW(ICompositionObject_StartAnimation(Object, String, Base));
    Drop(String);
    String = Name(L"RightInset");
    SHOW(ICompositionObject_StartAnimation(Object, String, Base));
    Drop(String);
    BatchEvents = 0;
    SHOW(ICompositor_GetCommitBatch(Compositor, CompositionBatchTypes_Animation, &Commit));
    SHOW(ICompositionCommitBatch_add_Completed(Commit, &BatchHandler, &Token));
    SHOW(ICompositorController_Commit(Controller));
    WaitBatch();
    ok(BatchEvents == 1, "%ld events came\n", BatchEvents);
    Pixel(Child, 5, 10, WHITE);
    Pixel(Child, 28, 10, WHITE);
    Pixel(Child, 31, 10, RED);
    Pixel(Child, 48, 10, RED);
    Pixel(Child, 52, 10, WHITE);
    Show();
    Pixel(Child, 28, 10, WHITE);
    Pixel(Child, 31, 10, RED);
    ICompositionCommitBatch_Release(Commit);
    ICompositionAnimation_Release(Base);
    IScalarKeyFrameAnimation_Release(Animation);
    ICompositionObject_Release(Object);
    ICompositionClip_Release(BaseClip);
    IInsetClip_Release(Clip);

    IVisualCollection_Release(Collection);
    IVisual_Release(Box);
    ISpriteVisual_Release(Moving);
    IVisual_Release(Root);
    ISpriteVisual_Release(RootSprite);
    IDesktopWindowTarget_Release(Desktop);
    DestroyWindow(Child);
}

static void TestVisibility(HWND Window)
{
    static const TimeSpan Short = { 200000 }, Endless = { 10000000000000 };
    ICompositionScopedBatch *Scoped;
    IBooleanKeyFrameAnimation *Animation;
    IScalarKeyFrameAnimation *Fade;
    IKeyFrameAnimation *Frames;
    IVisualCollection *Collection;
    ISpriteVisual *RootSprite, *Moving;
    IDesktopWindowTarget *Desktop;
    ICompositor6 *Sixth;
    IVisual *Root, *Box;
    boolean Visible;
    HRESULT Result;
    INT32 Count;
    HWND Child;

    Result = ICompositor_QueryInterface(Compositor, &IID_ICompositor6, (void **)&Sixth);
    ok(Result == S_OK, "ICompositor6 gave %#lx\n", Result);
    if (FAILED(Result))
        return;
    Child = CreateWindowExW(0, L"static", NULL, WS_CHILD | WS_VISIBLE, 0, 0, 100, 100, Window, NULL, NULL, NULL);
    RootSprite = Sprite(&Root, WHITE, 0.0f, 0.0f, 100.0f, 100.0f);
    Moving = Sprite(&Box, RED, 0.0f, 0.0f, 20.0f, 20.0f);
    Collection = Children(RootSprite);
    SHOW(IVisualCollection_InsertAtTop(Collection, Box));
    Desktop = Target(Child, Root);
    Show();
    Pixel(Child, 10, 10, RED);

    /* The value holds until the next key frame, and the last one stays */
    SHOW(ICompositor6_CreateBooleanKeyFrameAnimation(Sixth, &Animation));
    SHOW(IBooleanKeyFrameAnimation_QueryInterface(Animation, &IID_IKeyFrameAnimation, (void **)&Frames));
    ok(FAILED(IBooleanKeyFrameAnimation_InsertKeyFrame(Animation, 1.5f, TRUE)), "the key 1.5 was taken\n");
    SHOW(IBooleanKeyFrameAnimation_InsertKeyFrame(Animation, 0.0f, TRUE));
    SHOW(IBooleanKeyFrameAnimation_InsertKeyFrame(Animation, 1.0f, FALSE));
    SHOW(IKeyFrameAnimation_get_KeyFrameCount(Frames, &Count));
    ok(Count == 2, "there are %d key frames\n", Count);
    ok(FAILED(Start(Box, L"Opacity", (IUnknown *)Animation)), "the opacity took a boolean animation\n");
    SHOW(IKeyFrameAnimation_put_Duration(Frames, Endless));
    SHOW(Start(Box, L"IsVisible", (IUnknown *)Animation));
    Show();
    Pixel(Child, 10, 10, RED);
    SHOW(IKeyFrameAnimation_put_Duration(Frames, Short));
    Scoped = Batch();
    SHOW(Start(Box, L"IsVisible", (IUnknown *)Animation));
    Finish(Scoped);
    Pixel(Child, 10, 10, WHITE);
    Show();
    Pixel(Child, 10, 10, WHITE);
    SHOW(IVisual_get_IsVisible(Box, &Visible));
    ok(!Visible, "the box is visible\n");
    IKeyFrameAnimation_Release(Frames);
    IBooleanKeyFrameAnimation_Release(Animation);

    /* A hidden visual comes back, together with its fade */
    SHOW(ICompositor6_CreateBooleanKeyFrameAnimation(Sixth, &Animation));
    SHOW(IBooleanKeyFrameAnimation_QueryInterface(Animation, &IID_IKeyFrameAnimation, (void **)&Frames));
    SHOW(IBooleanKeyFrameAnimation_InsertKeyFrame(Animation, 0.0f, TRUE));
    SHOW(IBooleanKeyFrameAnimation_InsertKeyFrame(Animation, 1.0f, TRUE));
    SHOW(IKeyFrameAnimation_put_Duration(Frames, Endless));
    Fade = Scalar(0.5f, 0.5f, 1000000000, 1, NULL);
    ok(FAILED(Start(Box, L"IsVisible", (IUnknown *)Fade)), "the visibility took a scalar animation\n");
    SHOW(Start(Box, L"IsVisible", (IUnknown *)Animation));
    SHOW(Start(Box, L"Opacity", (IUnknown *)Fade));
    Show();
    Pixel(Child, 10, 10, RGB(255, 127, 127));
    IScalarKeyFrameAnimation_Release(Fade);
    IKeyFrameAnimation_Release(Frames);
    IBooleanKeyFrameAnimation_Release(Animation);

    /* Setting the property disconnects the animation */
    SHOW(IVisual_put_IsVisible(Box, FALSE));
    Show();
    Pixel(Child, 10, 10, WHITE);
    SHOW(IVisual_put_Opacity(Box, 1.0f));
    SHOW(IVisual_put_IsVisible(Box, TRUE));
    Show();
    Pixel(Child, 10, 10, RED);

    IVisualCollection_Release(Collection);
    IVisual_Release(Box);
    ISpriteVisual_Release(Moving);
    IVisual_Release(Root);
    ISpriteVisual_Release(RootSprite);
    IDesktopWindowTarget_Release(Desktop);
    ICompositor6_Release(Sixth);
    DestroyWindow(Child);
}

static void TestMatrix(HWND Window)
{
    static const Matrix4x4 Identity = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    static const Matrix4x4 Turned = { 0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 60, 10, 0, 1 };
    static const Matrix4x4 Large = { 2, 0, 0, 0, 0, 3, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    IVisualCollection *Collection, *Inner;
    ISpriteVisual *RootSprite, *Outer, *Leaf;
    IDesktopWindowTarget *Desktop;
    IVisual *Root, *Box, *Child;
    HRESULT Result;
    Matrix4x4 Value;
    HWND Host;

    Host = CreateWindowExW(0, L"static", NULL, WS_CHILD | WS_VISIBLE, 0, 0, 100, 100, Window, NULL, NULL, NULL);
    RootSprite = Sprite(&Root, WHITE, 0.0f, 0.0f, 100.0f, 100.0f);
    Outer = Sprite(&Box, RED, 10.0f, 5.0f, 40.0f, 20.0f);
    Leaf = Sprite(&Child, BLUE, 30.0f, 0.0f, 10.0f, 10.0f);
    Collection = Children(RootSprite);
    Inner = Children(Outer);
    SHOW(IVisualCollection_InsertAtTop(Collection, Box));
    SHOW(IVisualCollection_InsertAtTop(Inner, Child));
    Desktop = Target(Host, Root);
    SHOW(IVisual_get_TransformMatrix(Box, &Value));
    ok(!memcmp(&Value, &Identity, sizeof(Value)), "the matrix does not start as the identity\n");
    Show();
    Pixel(Host, 12, 23, RED);
    Pixel(Host, 45, 10, BLUE);

    /* A quarter turn that moves the box, then the offset; the children follow */
    SHOW(IVisual_put_TransformMatrix(Box, Turned));
    SHOW(IVisual_get_TransformMatrix(Box, &Value));
    ok(!memcmp(&Value, &Turned, sizeof(Value)), "the matrix did not stay\n");
    Show();
    Pixel(Host, 12, 23, WHITE);
    Pixel(Host, 48, 20, WHITE);
    Pixel(Host, 52, 17, RED);
    Pixel(Host, 68, 17, RED);
    Pixel(Host, 72, 17, WHITE);
    Pixel(Host, 60, 13, WHITE);
    Pixel(Host, 52, 53, RED);
    Pixel(Host, 65, 50, BLUE);
    Pixel(Host, 65, 57, WHITE);

    /* The matrix ignores the center point */
    SHOW(IVisual_put_CenterPoint(Box, ((Vector3){ 20.0f, 10.0f, 0.0f })));
    SHOW(IVisual_put_TransformMatrix(Box, Large));
    Show();
    Pixel(Host, 8, 10, WHITE);
    Pixel(Host, 11, 6, RED);
    Pixel(Host, 11, 63, RED);
    Pixel(Host, 11, 67, WHITE);
    Pixel(Host, 88, 33, BLUE);
    Pixel(Host, 88, 37, RED);
    Pixel(Host, 92, 37, WHITE);

    SHOW(IVisual_put_TransformMatrix(Box, Identity));
    Show();
    Pixel(Host, 12, 23, RED);
    Pixel(Host, 12, 27, WHITE);
    Pixel(Host, 45, 10, BLUE);

    IVisualCollection_Release(Collection);
    IVisualCollection_Release(Inner);
    IVisual_Release(Box);
    IVisual_Release(Child);
    ISpriteVisual_Release(Outer);
    ISpriteVisual_Release(Leaf);
    IVisual_Release(Root);
    ISpriteVisual_Release(RootSprite);
    IDesktopWindowTarget_Release(Desktop);
    DestroyWindow(Host);
}

static void TestCompositeModes(HWND Window)
{
    CompositionCompositeMode Mode = 77;
    CompositionBackfaceVisibility Backface = 77;
    IVisualCollection *Collection, *Inner;
    ISpriteVisual *RootSprite, *Outer, *Child;
    IVisual *Root, *OuterVisual, *ChildVisual;
    IDesktopWindowTarget *Desktop;
    HRESULT Result;
    HWND Static;

    Static = CreateWindowExW(0, L"static", NULL, WS_CHILD | WS_VISIBLE, 0, 0, 200, 120, Window, NULL, NULL, NULL);
    RootSprite = Sprite(&Root, RED, 0.0f, 0.0f, 200.0f, 120.0f);
    Outer = Sprite(&OuterVisual, WHITE, 10.0f, 10.0f, 100.0f, 100.0f);
    Child = Sprite(&ChildVisual, WHITE, 20.0f, 20.0f, 40.0f, 40.0f);
    Collection = Children(RootSprite);
    Inner = Children(Outer);
    SHOW(IVisualCollection_InsertAtTop(Collection, OuterVisual));
    SHOW(IVisualCollection_InsertAtTop(Inner, ChildVisual));
    Desktop = Target(Static, Root);

    SHOW(IVisual_get_BackfaceVisibility(ChildVisual, &Backface));
    ok(Backface == CompositionBackfaceVisibility_Inherit, "the backface visibility is %d\n", Backface);
    SHOW(IVisual_put_BackfaceVisibility(ChildVisual, CompositionBackfaceVisibility_Hidden));
    SHOW(IVisual_get_BackfaceVisibility(ChildVisual, &Backface));
    ok(Backface == CompositionBackfaceVisibility_Hidden, "the backface visibility is %d\n", Backface);

    SHOW(IVisual_get_CompositeMode(OuterVisual, &Mode));
    ok(Mode == CompositionCompositeMode_Inherit, "the mode is %d\n", Mode);
    Show();
    Pixel(Static, 15, 15, WHITE);
    Pixel(Static, 50, 50, WHITE);

    /* White inverts red to cyan, and the inherited mode inverts that back */
    SHOW(IVisual_put_CompositeMode(OuterVisual, CompositionCompositeMode_DestinationInvert));
    SHOW(IVisual_get_CompositeMode(OuterVisual, &Mode));
    ok(Mode == CompositionCompositeMode_DestinationInvert, "the mode is %d\n", Mode);
    SHOW(IVisual_get_CompositeMode(ChildVisual, &Mode));
    ok(Mode == CompositionCompositeMode_Inherit, "the child mode is %d\n", Mode);
    Show();
    Pixel(Static, 5, 5, RED);
    Pixel(Static, 15, 15, RGB(0, 255, 255));
    Pixel(Static, 50, 50, RED);

    SHOW(IVisual_put_CompositeMode(ChildVisual, CompositionCompositeMode_SourceOver));
    Show();
    Pixel(Static, 15, 15, RGB(0, 255, 255));
    Pixel(Static, 50, 50, WHITE);

    SHOW(IVisual_put_CompositeMode(OuterVisual, CompositionCompositeMode_Inherit));
    Show();
    Pixel(Static, 15, 15, WHITE);

    IDesktopWindowTarget_Release(Desktop);
    IVisualCollection_Release(Inner);
    IVisualCollection_Release(Collection);
    IVisual_Release(ChildVisual);
    ISpriteVisual_Release(Child);
    IVisual_Release(OuterVisual);
    ISpriteVisual_Release(Outer);
    IVisual_Release(Root);
    ISpriteVisual_Release(RootSprite);
    DestroyWindow(Static);
}

/* A compositor without a controller commits by itself when the dispatcher queue runs */
static void TestPlain(HWND Window, PRO_ACTIVATE_INSTANCE Activate, PWINDOWS_CREATE_STRING_REFERENCE CreateReference)
{
    static const WCHAR Name[] = L"Windows.UI.Composition.Compositor";
    ICompositor *Controlled = Compositor;
    IDesktopWindowTarget *Desktop;
    IInspectable *Instance = NULL;
    ISpriteVisual *RootSprite;
    HSTRING_HEADER Header;
    HSTRING Class;
    HRESULT Result;
    IVisual *Root;
    MSG Message;
    HWND Child;

    SHOW(CreateReference(Name, RTL_NUMBER_OF(Name) - 1, &Header, &Class));
    Result = Activate(Class, &Instance);
    ok(Result == S_OK, "RoActivateInstance gave %#lx\n", Result);
    if (FAILED(Result))
        return;
    SHOW(IInspectable_QueryInterface(Instance, &IID_ICompositor, (void **)&Compositor));
    Child = CreateWindowExW(0, L"static", NULL, WS_CHILD | WS_VISIBLE, 0, 0, 200, 120, Window, NULL, NULL, NULL);
    RootSprite = Sprite(&Root, GREEN, 0.0f, 0.0f, 200.0f, 120.0f);
    Desktop = Target(Child, Root);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    SHOW(Flush());
    SHOW(Flush());
    Pixel(Child, 50, 50, GREEN);

    IVisual_Release(Root);
    ISpriteVisual_Release(RootSprite);
    IDesktopWindowTarget_Release(Desktop);
    DestroyWindow(Child);
    ICompositor_Release(Compositor);
    IInspectable_Release(Instance);
    Compositor = Controlled;
}

START_TEST(winrt_composition)
{
    static const WCHAR Name[] = L"Windows.UI.Composition.Core.CompositorController";
    static const WCHAR Plain[] = L"Windows.UI.Composition.Compositor";
    PWINDOWS_CREATE_STRING_REFERENCE CreateReference;
    DispatcherQueueOptions Options = { sizeof(Options), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE };
    PCREATE_DISPATCHER_QUEUE_CONTROLLER CreateQueue;
    PDISPATCHERQUEUECONTROLLER Queue = NULL;
    PRO_ACTIVATE_INSTANCE Activate;
    PRO_INITIALIZE Initialize;
    IInspectable *Instance = NULL;
    HMODULE Combase = LoadLibraryW(L"combase.dll");
    ID3D11Device *Device = NULL;
    HSTRING_HEADER Header;
    HSTRING Class;
    HRESULT Result;
    HWND Window;

    Initialize = (PRO_INITIALIZE)GetProcAddress(Combase, "RoInitialize");
    Activate = (PRO_ACTIVATE_INSTANCE)GetProcAddress(Combase, "RoActivateInstance");
    CreateReference = (PWINDOWS_CREATE_STRING_REFERENCE)GetProcAddress(Combase, "WindowsCreateStringReference");
    Flush = (PDWM_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    CreateQueue = (PCREATE_DISPATCHER_QUEUE_CONTROLLER)GetProcAddress(LoadLibraryW(L"coremessaging.dll"), "CreateDispatcherQueueController");
    if (!CreateQueue || !Initialize || !Activate || !CreateReference || !Flush)
    {
        skip("combase, coremessaging or dwmapi lacks an export\n");
        return;
    }
    Initialize(RO_INIT_SINGLETHREADED);
    SHOW(CreateReference(Name, RTL_NUMBER_OF(Name) - 1, &Header, &Class));
    Result = Activate(Class, &Instance);
    ok(Result == E_ACCESSDENIED, "RoActivateInstance without a dispatcher queue gave %#lx\n", Result);
    ok(Instance == NULL, "RoActivateInstance without a dispatcher queue gave an object\n");
    SHOW(CreateReference(Plain, RTL_NUMBER_OF(Plain) - 1, &Header, &Class));
    Result = Activate(Class, &Instance);
    ok(Result == E_ACCESSDENIED, "RoActivateInstance of a compositor without a dispatcher queue gave %#lx\n", Result);
    SHOW(CreateReference(Name, RTL_NUMBER_OF(Name) - 1, &Header, &Class));
    SHOW(CreateQueue(Options, &Queue));
    Result = Activate(Class, &Instance);
    ok(Result == S_OK, "RoActivateInstance gave %#lx\n", Result);
    if (FAILED(Result))
        return;
    SHOW(IInspectable_QueryInterface(Instance, &IID_ICompositorController, (void **)&Controller));
    SHOW(ICompositorController_get_Compositor(Controller, &Compositor));

    Window = CreateWindowExW(WS_EX_TOPMOST, L"static", NULL, WS_POPUP | WS_VISIBLE, 100, 100, 200, 120, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    UpdateWindow(Window);
    Result = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
                               &Device, NULL, NULL);
    ok(Result == S_OK, "D3D11CreateDevice gave %#lx\n", Result);

    TestTree(Window);
    if (Device)
        TestBrushes(Window, Device);
    TestChildWindow(Window);
    TestCompositeModes(Window);
    TestMatrix(Window);
    TestCompletion();
    TestPlain(Window, Activate, CreateReference);
    BatchDone = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (TestBatches())
    {
        TestAnimations(Window);
        TestVisibility(Window);
    }
    CloseHandle(BatchDone);

    if (Device)
        ID3D11Device_Release(Device);
    ICompositor_Release(Compositor);
    ICompositorController_Release(Controller);
    IInspectable_Release(Instance);
    DestroyWindow(Window);
}
