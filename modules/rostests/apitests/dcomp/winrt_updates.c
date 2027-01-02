/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a Windows.UI.Composition tree shows after unusual values, a resize and a change under an animation
 * COPYRIGHT:   Copyright 2027 LiberNT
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
static PWINDOWS_CREATE_STRING_REFERENCE CreateReference;

static void Present(void)
{
    HRESULT Result;
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    SHOW(Flush());
    SHOW(Flush());
}

static void Show(void)
{
    HRESULT Result;

    SHOW(ICompositorController_Commit(Controller));
    Present();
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

static void Insert(ISpriteVisual *Parent, IVisual *Child)
{
    IContainerVisual *Container;
    IVisualCollection *Children;
    HRESULT Result;

    SHOW(ISpriteVisual_QueryInterface(Parent, &IID_IContainerVisual, (void **)&Container));
    SHOW(IContainerVisual_get_Children(Container, &Children));
    SHOW(IVisualCollection_InsertAtTop(Children, Child));
    IVisualCollection_Release(Children);
    IContainerVisual_Release(Container);
}

static void Adjust(IVisual *Visual, float X, float Y)
{
    const Vector2 Whole = { X, Y };
    IVisual2 *Visual2;
    HRESULT Result;

    SHOW(IVisual_QueryInterface(Visual, &IID_IVisual2, (void **)&Visual2));
    SHOW(IVisual2_put_RelativeSizeAdjustment(Visual2, Whole));
    IVisual2_Release(Visual2);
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

static void TestOpacity(HWND Window)
{
    static const struct { float Opacity; COLORREF Color; } Values[] = { { 2.0f, RED }, { -1.0f, WHITE }, { 1.0f, RED } };
    IVisual *Root, *First, *Second;
    ISpriteVisual *RootSprite = Sprite(&Root, WHITE, 0, 0, 200, 120);
    ISpriteVisual *FirstSprite = Sprite(&First, RED, 10, 10, 40, 40), *SecondSprite = Sprite(&Second, BLUE, 0, 60, 20, 20);
    IDesktopWindowTarget *Desktop = Target(Window, Root);
    HRESULT Result;
    UINT i;

    Insert(RootSprite, First);
    Insert(RootSprite, Second);
    for (i = 0; i < RTL_NUMBER_OF(Values); i++)
    {
        const Vector3 Offset = { 60.0f + 40.0f * i, 60.0f, 0.0f };

        trace("opacity %f\n", Values[i].Opacity);
        SHOW(IVisual_put_Opacity(First, Values[i].Opacity));
        SHOW(IVisual_put_Offset(Second, Offset));
        Show();
        Pixel(Window, 30, 30, Values[i].Color);
        Pixel(Window, 70 + 40 * i, 70, BLUE);
        Pixel(Window, 30 + 40 * i, 70, WHITE);
    }
    IDesktopWindowTarget_Release(Desktop);
    IVisual_Release(Second);
    IVisual_Release(First);
    IVisual_Release(Root);
    ISpriteVisual_Release(SecondSprite);
    ISpriteVisual_Release(FirstSprite);
    ISpriteVisual_Release(RootSprite);
}

static void TestResize(HWND Window)
{
    IVisual *Root, *Box;
    ISpriteVisual *RootSprite = Sprite(&Root, GREEN, 0, 0, 0, 0), *BoxSprite = Sprite(&Box, RED, 0, 0, 0, 20);
    IDesktopWindowTarget *Desktop = Target(Window, Root);

    Adjust(Root, 1.0f, 1.0f);
    Adjust(Box, 0.5f, 0.0f);
    Insert(RootSprite, Box);
    Show();
    Pixel(Window, 90, 10, RED);
    Pixel(Window, 110, 10, GREEN);
    Pixel(Window, 190, 110, GREEN);
    ok(SetWindowPos(Window, NULL, 0, 0, 300, 180, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE), "no larger window\n");
    Present();
    Pixel(Window, 140, 10, RED);
    Pixel(Window, 160, 10, GREEN);
    Pixel(Window, 290, 170, GREEN);
    ok(SetWindowPos(Window, NULL, 0, 0, 200, 120, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE), "no smaller window\n");
    Present();
    Pixel(Window, 90, 10, RED);
    Pixel(Window, 110, 10, GREEN);
    IDesktopWindowTarget_Release(Desktop);
    IVisual_Release(Box);
    IVisual_Release(Root);
    ISpriteVisual_Release(BoxSprite);
    ISpriteVisual_Release(RootSprite);
}

static void TestAnchor(HWND Window)
{
    static const WCHAR Name[] = L"Offset.X";
    const Vector2 Anchor = { 1.0f, 0.0f }, Size = { 40.0f, 40.0f };
    const TimeSpan Duration = { 10000000 };
    IVisual *Root, *Box;
    ISpriteVisual *RootSprite = Sprite(&Root, WHITE, 0, 0, 200, 120), *BoxSprite = Sprite(&Box, RED, 0, 20, 20, 20);
    IDesktopWindowTarget *Desktop = Target(Window, Root);
    IScalarKeyFrameAnimation *Scalar;
    ICompositionAnimation *Animation;
    IKeyFrameAnimation *Frames;
    ICompositionObject *Object;
    HSTRING_HEADER Header;
    HSTRING Property;
    HRESULT Result;

    Insert(RootSprite, Box);
    SHOW(CreateReference(Name, RTL_NUMBER_OF(Name) - 1, &Header, &Property));
    SHOW(ICompositor_CreateScalarKeyFrameAnimation(Compositor, &Scalar));
    SHOW(IScalarKeyFrameAnimation_InsertKeyFrame(Scalar, 0.0f, 100.0f));
    SHOW(IScalarKeyFrameAnimation_InsertKeyFrame(Scalar, 1.0f, 100.0f));
    SHOW(IScalarKeyFrameAnimation_QueryInterface(Scalar, &IID_IKeyFrameAnimation, (void **)&Frames));
    SHOW(IKeyFrameAnimation_put_Duration(Frames, Duration));
    SHOW(IKeyFrameAnimation_put_IterationBehavior(Frames, AnimationIterationBehavior_Forever));
    SHOW(IScalarKeyFrameAnimation_QueryInterface(Scalar, &IID_ICompositionAnimation, (void **)&Animation));
    SHOW(IVisual_QueryInterface(Box, &IID_ICompositionObject, (void **)&Object));
    SHOW(ICompositionObject_StartAnimation(Object, Property, Animation));
    Show();
    Pixel(Window, 110, 30, RED);
    Pixel(Window, 90, 30, WHITE);
    SHOW(IVisual_put_AnchorPoint(Box, Anchor));
    SHOW(IVisual_put_Size(Box, Size));
    Show();
    Pixel(Window, 110, 30, WHITE);
    Pixel(Window, 90, 30, RED);
    Pixel(Window, 65, 55, RED);
    Pixel(Window, 50, 30, WHITE);
    SHOW(ICompositionObject_StopAnimation(Object, Property));
    Show();
    Pixel(Window, 90, 30, RED);
    ICompositionObject_Release(Object);
    ICompositionAnimation_Release(Animation);
    IKeyFrameAnimation_Release(Frames);
    IScalarKeyFrameAnimation_Release(Scalar);
    IDesktopWindowTarget_Release(Desktop);
    IVisual_Release(Box);
    IVisual_Release(Root);
    ISpriteVisual_Release(BoxSprite);
    ISpriteVisual_Release(RootSprite);
}

START_TEST(winrt_updates)
{
    static const WCHAR Name[] = L"Windows.UI.Composition.Core.CompositorController";
    DispatcherQueueOptions Options = { sizeof(Options), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE };
    PCREATE_DISPATCHER_QUEUE_CONTROLLER CreateQueue;
    PDISPATCHERQUEUECONTROLLER Queue = NULL;
    PRO_ACTIVATE_INSTANCE Activate;
    PRO_INITIALIZE Initialize;
    IInspectable *Instance = NULL;
    HMODULE Combase = LoadLibraryW(L"combase.dll");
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
    SHOW(CreateQueue(Options, &Queue));
    SHOW(CreateReference(Name, RTL_NUMBER_OF(Name) - 1, &Header, &Class));
    Result = Activate(Class, &Instance);
    ok(Result == S_OK, "RoActivateInstance gave %#lx\n", Result);
    if (FAILED(Result))
        return;
    SHOW(IInspectable_QueryInterface(Instance, &IID_ICompositorController, (void **)&Controller));
    SHOW(ICompositorController_get_Compositor(Controller, &Compositor));
    Window = CreateWindowExW(WS_EX_TOPMOST, L"static", NULL, WS_POPUP | WS_VISIBLE, 100, 100, 200, 120, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    UpdateWindow(Window);
    TestOpacity(Window);
    TestResize(Window);
    TestAnchor(Window);
    ICompositor_Release(Compositor);
    ICompositorController_Release(Controller);
    IInspectable_Release(Instance);
    DestroyWindow(Window);
}
