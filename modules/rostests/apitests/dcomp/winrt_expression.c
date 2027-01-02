/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the property sets and the expression animations of Windows.UI.Composition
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

#include "winrt_formulas.h"
#define WHITE RGB(255, 255, 255)

#define SHOW(expr) do { Result = expr; ok(Result == S_OK, #expr " gave %#lx\n", Result); } while (0)

typedef HRESULT (WINAPI *PRO_ACTIVATE_INSTANCE)(HSTRING Class, IInspectable **Instance);
typedef HRESULT (WINAPI *PRO_INITIALIZE)(RO_INIT_TYPE Type);
typedef HRESULT (WINAPI *PDWM_FLUSH)(void);
typedef HRESULT (WINAPI *PCREATE_DISPATCHER_QUEUE_CONTROLLER)(DispatcherQueueOptions Options,
                                                              PDISPATCHERQUEUECONTROLLER *Controller);

static PDWM_FLUSH Flush;
static ICompositorController *Controller;
static ICompositor *Compositor;

static HANDLE BatchDone;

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
    SetEvent(BatchDone);
    return S_OK;
}

static ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgsVtbl BatchVtbl =
{
    Batch_QueryInterface, Batch_AddRef, Batch_Release, Batch_Invoke
};
static ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs BatchHandler = { &BatchVtbl };

static void WaitBatch(void)
{
    MSG Message;

    while (MsgWaitForMultipleObjects(1, &BatchDone, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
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

static PCWSTR Text(HSTRING String)
{
    static PCWSTR (WINAPI *Read)(HSTRING String, UINT32 *Length);

    if (!Read)
        Read = (PVOID)GetProcAddress(GetModuleHandleW(L"combase.dll"), "WindowsGetStringRawBuffer");
    return Read(String, NULL);
}

static ICompositionObject *Object(void *Interface)
{
    ICompositionObject *Object = NULL;
    HRESULT Result;

    SHOW(IUnknown_QueryInterface((IUnknown *)Interface, &IID_ICompositionObject, (void **)&Object));
    ICompositionObject_Release(Object);
    return Object;
}

static ICompositionPropertySet *NewSet(void)
{
    ICompositionPropertySet *Set = NULL;
    HRESULT Result;

    SHOW(ICompositor_CreatePropertySet(Compositor, &Set));
    return Set;
}

static void PutScalar(ICompositionPropertySet *Set, PCWSTR Key, float Value)
{
    HSTRING String = Name(Key);
    HRESULT Result;

    SHOW(ICompositionPropertySet_InsertScalar(Set, String, Value));
    Drop(String);
}

static void PutVector2(ICompositionPropertySet *Set, PCWSTR Key, float X, float Y)
{
    const Vector2 Value = { X, Y };
    HSTRING String = Name(Key);
    HRESULT Result;

    SHOW(ICompositionPropertySet_InsertVector2(Set, String, Value));
    Drop(String);
}

static ICompositionAnimation *Formula(PCWSTR Text)
{
    ICompositionAnimation *Animation = NULL;
    IExpressionAnimation *Expression = NULL;
    HSTRING String = Name(Text);
    HRESULT Result;

    SHOW(ICompositor_CreateExpressionAnimationWithExpression(Compositor, String, &Expression));
    Drop(String);
    if (!Expression)
        return NULL;
    SHOW(IExpressionAnimation_QueryInterface(Expression, &IID_ICompositionAnimation, (void **)&Animation));
    IExpressionAnimation_Release(Expression);
    return Animation;
}

static void Refer(ICompositionAnimation *Animation, PCWSTR Key, void *Interface)
{
    HSTRING String = Name(Key);
    HRESULT Result;

    SHOW(ICompositionAnimation_SetReferenceParameter(Animation, String, Object(Interface)));
    Drop(String);
}

static HRESULT Start(void *Interface, PCWSTR Property, ICompositionAnimation *Animation)
{
    HSTRING String = Name(Property);
    HRESULT Result = ICompositionObject_StartAnimation(Object(Interface), String, Animation);

    Drop(String);
    return Result;
}

/* Starts an expression that knows one object under the name PS. */
static HRESULT Follow(void *Interface, PCWSTR Property, PCWSTR Text, void *Reference)
{
    ICompositionAnimation *Animation = Formula(Text);
    HRESULT Result;

    if (Reference)
        Refer(Animation, L"PS", Reference);
    Result = Start(Interface, Property, Animation);
    ICompositionAnimation_Release(Animation);
    return Result;
}

static BOOL TestObjects(void)
{
    IExpressionAnimation *Expression = NULL;
    ICompositionPropertySet *Set = NULL;
    HSTRING String, Read = NULL;
    HRESULT Result;

    SHOW(ICompositor_CreateExpressionAnimation(Compositor, &Expression));
    SHOW(ICompositor_CreatePropertySet(Compositor, &Set));
    if (!Expression || !Set)
        return FALSE;
    String = Name(L"PS.size / 2");
    SHOW(IExpressionAnimation_put_Expression(Expression, String));
    SHOW(IExpressionAnimation_get_Expression(Expression, &Read));
    ok(!wcscmp(Text(Read), L"PS.size / 2"), "the expression is %ls\n", Text(Read));
    Drop(Read);
    Drop(String);
    ok(IExpressionAnimation_Release(Expression) == 0, "the animation is still in use\n");
    ok(ICompositionPropertySet_Release(Set) == 0, "the property set is still in use\n");
    return TRUE;
}

#define WIDE_(Text) L##Text
#define WIDE(Text) WIDE_(Text)
#define VALUE(Kind, Type, ...) do { \
    const Type Expected = { __VA_ARGS__ }; \
    Type Read; \
    CompositionGetValueStatus Status = 9; \
    HSTRING Key = Name(WIDE("The" #Kind)); \
    memset(&Read, 0xcc, sizeof(Read)); \
    SHOW(ICompositionPropertySet_TryGet##Kind(Set, Key, &Read, &Status)); \
    ok(Status == CompositionGetValueStatus_NotFound, #Kind ": the status is %d before the insertion\n", Status); \
    SHOW(ICompositionPropertySet_Insert##Kind(Set, Key, Expected)); \
    SHOW(ICompositionPropertySet_TryGet##Kind(Set, Key, &Read, &Status)); \
    ok(Status == CompositionGetValueStatus_Succeeded, #Kind ": the status is %d\n", Status); \
    ok(!memcmp(&Read, &Expected, sizeof(Read)), #Kind ": another value came back\n"); \
    SHOW(ICompositionPropertySet_TryGetScalar(Set, Key, &Number, &Status)); \
    ok(Status == (sizeof(#Kind) == sizeof("Scalar") && #Kind[0] == 'S' ? CompositionGetValueStatus_Succeeded : \
                  CompositionGetValueStatus_TypeMismatch), #Kind ": the status is %d for a scalar\n", Status); \
    Drop(Key); \
} while (0)

static void TestValues(void)
{
    ICompositionPropertySet *Set = NewSet();
    ICompositionPropertySet2 *Set2 = NULL;
    CompositionGetValueStatus Status = 9;
    HSTRING Key;
    float Number;
    boolean Flag = 7;
    HRESULT Result;

    VALUE(Color, struct __x_ABI_CWindows_CUI_CColor, 1, 2, 3, 4);
    VALUE(Matrix3x2, Matrix3x2, 1, 2, 3, 4, 5, 6);
    VALUE(Matrix4x4, Matrix4x4, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16);
    VALUE(Quaternion, Quaternion, 1, 2, 3, 4);
    VALUE(Scalar, FLOAT, 1.5f);
    VALUE(Vector2, Vector2, 1, 2);
    VALUE(Vector3, Vector3, 1, 2, 3);
    VALUE(Vector4, Vector4, 1, 2, 3, 4);

    PutScalar(Set, L"TheScalar", 2.5f);
    Key = Name(L"TheScalar");
    SHOW(ICompositionPropertySet_TryGetScalar(Set, Key, &Number, &Status));
    ok(Status == CompositionGetValueStatus_Succeeded && Number == 2.5f, "the status is %d, the number %f\n", Status, Number);
    Drop(Key);

    SHOW(ICompositionPropertySet_QueryInterface(Set, &IID_ICompositionPropertySet2, (void **)&Set2));
    if (Set2)
    {
        Key = Name(L"Flag");
        SHOW(ICompositionPropertySet2_InsertBoolean(Set2, Key, TRUE));
        SHOW(ICompositionPropertySet2_TryGetBoolean(Set2, Key, &Flag, &Status));
        ok(Status == CompositionGetValueStatus_Succeeded && Flag == TRUE, "the status is %d, the flag %d\n", Status, Flag);
        Drop(Key);
        ICompositionPropertySet2_Release(Set2);
    }
    ICompositionPropertySet_Release(Set);
}

static void TestErrors(IVisual *Visual)
{
    ICompositionPropertySet *Set = NewSet();

    PutVector2(Set, L"size", 10, 10);
    ok(FAILED(Follow(Visual, L"Opacity", L"", NULL)), "an empty expression was started\n");
    ok(FAILED(Follow(Visual, L"Opacity", L"1 +", NULL)), "half an expression was started\n");
    ok(FAILED(Follow(Visual, L"Opacity", L"Vector2(1, 1)", NULL)), "an expression of another type was started\n");
    ok(FAILED(Follow(Visual, L"Opacity", L"PS.size.x", NULL)), "an expression with an unknown name was started\n");
    ok(FAILED(Follow(Visual, L"Opacity", L"PS.missing", Set)), "an expression with an unknown property was started\n");
    ok(FAILED(Follow(Visual, L"Missing", L"1", NULL)), "an unknown property was animated\n");
    ICompositionPropertySet_Release(Set);
}

static void TestFollow(HWND Window, IVisual *Red, IVisual *Green)
{
    ICompositionPropertySet *Set = NewSet(), *Chained = NewSet();
    const Vector3 Offset = { 20, 60, 0 };
    ICompositionAnimation *Animation;
    HSTRING Key;
    HRESULT Result;

    PutVector2(Set, L"size", 80, 40);
    SHOW(Follow(Red, L"Size", L"PS.size * 0.5", Set));
    SHOW(Follow(Red, L"Offset", L"Vector3(PS.size.x / 2, 0, 0)", Set));
    Show();
    Pixel(Window, 39, 10, WHITE);
    Pixel(Window, 41, 10, RED);
    Pixel(Window, 78, 18, RED);
    Pixel(Window, 82, 10, WHITE);
    Pixel(Window, 50, 22, WHITE);

    PutVector2(Set, L"size", 160, 80);
    Show();
    Pixel(Window, 78, 10, WHITE);
    Pixel(Window, 82, 10, RED);
    Pixel(Window, 158, 38, RED);
    Pixel(Window, 100, 42, WHITE);

    /* the green one goes 60 below the red one, through a second property set */
    PutScalar(Chained, L"left", 0);
    SHOW(Follow(Chained, L"left", L"PS.Offset.X - 60", Red));
    SHOW(Follow(Green, L"Offset", L"Vector3(PS.left, 60, 0)", Chained));
    Show();
    Pixel(Window, 18, 70, WHITE);
    Pixel(Window, 22, 70, GREEN);
    PutVector2(Set, L"size", 200, 80);
    Show();
    Pixel(Window, 38, 70, WHITE);
    Pixel(Window, 42, 70, GREEN);

    /* a value parameter is copied at the start, a property set stays with its expressions */
    Animation = Formula(L"PS.size * factor");
    Refer(Animation, L"PS", Set);
    Key = Name(L"factor");
    SHOW(ICompositionAnimation_SetScalarParameter(Animation, Key, 0.25f));
    SHOW(Start(Red, L"Size", Animation));
    SHOW(ICompositionAnimation_SetScalarParameter(Animation, Key, 1.0f));
    Drop(Key);
    ICompositionAnimation_Release(Animation);
    Show();
    Pixel(Window, 102, 18, RED);
    Pixel(Window, 148, 18, RED);
    Pixel(Window, 152, 18, WHITE);
    Pixel(Window, 110, 22, WHITE);
    ok(ICompositionPropertySet_Release(Chained) == 0, "an expression counts as a reference of its property set\n");
    PutVector2(Set, L"size", 120, 80);
    Show();
    Pixel(Window, 62, 18, RED);
    Pixel(Window, 88, 18, RED);
    Pixel(Window, 92, 18, WHITE);
    Pixel(Window, 38, 70, WHITE);
    Pixel(Window, 42, 70, GREEN);

    /* setting the property ends the expression */
    SHOW(IVisual_put_Offset(Red, Offset));
    PutVector2(Set, L"size", 160, 80);
    Show();
    Pixel(Window, 22, 78, RED);
    Pixel(Window, 58, 78, RED);
    Pixel(Window, 62, 78, WHITE);

    Key = Name(L"Size");
    SHOW(ICompositionObject_StopAnimation(Object(Red), Key));
    Drop(Key);
    PutVector2(Set, L"size", 40, 40);
    Show();
    Pixel(Window, 58, 78, RED);
    ICompositionPropertySet_Release(Set);
}

static int Width(HWND Window)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), 200, -1, 1, 32, BI_RGB } };
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    POINT Point = { 0, 5 };
    DWORD *Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    int i, Count = 0;

    ClientToScreen(Window, &Point);
    BitBlt(Memory, 0, 0, 200, 1, Screen, Point.x, Point.y, SRCCOPY);
    GdiFlush();
    for (i = 0; i < 200; i++)
        Count += GetBValue(Bits[i]) > 200 && GetGValue(Bits[i]) < 50 && GetRValue(Bits[i]) < 50;
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    return Count;
}

static void Width_(int Line, HWND Window, int Expected)
{
    const int Result = Width(Window);

    ok_(__FILE__, Line)(abs(Result - Expected) <= 1, "the sprite is %d pixels wide, not %d\n", Result, Expected);
}
#define WidthIs(Window, Expected) Width_(__LINE__, Window, Expected)

static void Fill(ICompositionPropertySet *Set)
{
    static const Matrix4x4 Cube = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    static const Matrix3x2 Plane = { 1, 2, 3, 4, 5, 6 };
    static const Quaternion Turn = { 1, 2, 3, 4 };
    static const Vector3 Three = { 1, 2, 3 };
    static const Vector4 Four = { 1, 2, 3, 4 };
    static const struct __x_ABI_CWindows_CUI_CColor Gray = { 255, 40, 50, 60 };
    ICompositionPropertySet2 *Set2;
    HRESULT Result;
    HSTRING Key;

#define INSERT(Text, Kind, Value) do { Key = Name(Text); SHOW(ICompositionPropertySet_Insert##Kind(Set, Key, Value)); Drop(Key); } while (0)
    PutScalar(Set, L"s", 2);
    PutVector2(Set, L"v2", 80, 40);
    INSERT(L"v3", Vector3, Three);
    INSERT(L"v4", Vector4, Four);
    INSERT(L"c", Color, Gray);
    INSERT(L"m3", Matrix3x2, Plane);
    INSERT(L"m4", Matrix4x4, Cube);
    INSERT(L"q", Quaternion, Turn);
#undef INSERT
    SHOW(ICompositionPropertySet_QueryInterface(Set, &IID_ICompositionPropertySet2, (void **)&Set2));
    Key = Name(L"b");
    SHOW(ICompositionPropertySet2_InsertBoolean(Set2, Key, TRUE));
    Drop(Key);
    ICompositionPropertySet2_Release(Set2);
}

static void StopX(IVisual *Visual)
{
    const Vector2 Size = { 10, 10 };
    HSTRING Key = Name(L"Size.X");
    HRESULT Result;

    SHOW(ICompositionObject_StopAnimation(Object(Visual), Key));
    SHOW(IVisual_put_Size(Visual, Size));
    Drop(Key);
}

static void TestFormulas(HWND Window, IVisual *Red)
{
    static const PCWSTR Types[] = { L"s", L"v2", L"v3", L"v4", L"c", L"m3", L"m4", L"q", L"b" };
    ICompositionPropertySet *Set = NewSet(), *Target;
    const Vector3 Origin = { 0, 0, 0 };
    WCHAR Type[8];
    HRESULT Result;
    UINT i, j;

    Fill(Set);
    for (i = 0; i < RTL_NUMBER_OF(FormulaTypes); i++)
    {
        Target = NewSet();
        Fill(Target);
        for (j = 0; j < RTL_NUMBER_OF(Types); j++)
        {
            BOOL Expected;

            wsprintfW(Type, L" %s ", Types[j]);
            Expected = wcsstr(FormulaTypes[i].Types, Type) != NULL;
            Result = Follow(Target, Types[j], FormulaTypes[i].Text, Set);
            ok(Result == (Expected ? S_OK : E_INVALIDARG), "%ls on a property of type %ls gave %#lx\n", FormulaTypes[i].Text, Types[j], Result);
        }
        ICompositionPropertySet_Release(Target);
    }
    SHOW(IVisual_put_Offset(Red, Origin));
    for (i = 0; i < RTL_NUMBER_OF(FormulaResults); i++)
    {
        int Shown;

        StopX(Red);
        Show();
        Result = Follow(Red, L"Size.X", FormulaResults[i].Text, Set);
        ok(Result == FormulaResults[i].Result, "%ls gave %#lx\n", FormulaResults[i].Text, Result);
        Show();
        Shown = Width(Window);
        ok(abs(Shown - FormulaResults[i].Width) <= 1, "%ls is %d, not %d\n", FormulaResults[i].Text, Shown, FormulaResults[i].Width);
    }
    StopX(Red);
    ICompositionPropertySet_Release(Set);
}

static ICompositionAnimation *Frames(BOOL Keys, float From, float To, INT64 Duration, AnimationStopBehavior Stop)
{
    IScalarKeyFrameAnimation *Scalar = NULL;
    ICompositionAnimation *Animation;
    IKeyFrameAnimation *Base;
    TimeSpan Span = { Duration };
    HRESULT Result;

    SHOW(ICompositor_CreateScalarKeyFrameAnimation(Compositor, &Scalar));
    if (Keys)
    {
        SHOW(IScalarKeyFrameAnimation_InsertKeyFrame(Scalar, 0.0f, From));
        SHOW(IScalarKeyFrameAnimation_InsertKeyFrame(Scalar, 1.0f, To));
    }
    SHOW(IScalarKeyFrameAnimation_QueryInterface(Scalar, &IID_IKeyFrameAnimation, (void **)&Base));
    SHOW(IScalarKeyFrameAnimation_QueryInterface(Scalar, &IID_ICompositionAnimation, (void **)&Animation));
    SHOW(IKeyFrameAnimation_put_Duration(Base, Span));
    SHOW(IKeyFrameAnimation_put_StopBehavior(Base, Stop));
    IKeyFrameAnimation_Release(Base);
    IScalarKeyFrameAnimation_Release(Scalar);
    return Animation;
}

static void Values_(int Line, IVisual *Visual, ICompositionPropertySet *Set, float Width, float Value)
{
    CompositionGetValueStatus Status = CompositionGetValueStatus_NotFound;
    HSTRING Key = Name(L"a");
    Vector2 Size = { -1, -1 };
    float Scalar = -1;
    HRESULT Result;

    SHOW(IVisual_get_Size(Visual, &Size));
    SHOW(ICompositionPropertySet_TryGetScalar(Set, Key, &Scalar, &Status));
    ok_(__FILE__, Line)(Size.X == Width, "the width reads %.9g, not %.9g\n", Size.X, Width);
    ok_(__FILE__, Line)(Status == CompositionGetValueStatus_Succeeded && Scalar == Value, "the scalar reads %.9g, not %.9g (status %d)\n",
                        Scalar, Value, Status);
    Drop(Key);
}
#define Values(Visual, Set, Width, Value) Values_(__LINE__, Visual, Set, Width, Value)

/* An animation changes what is shown; the program reads its own value until the animation has ended by itself */
static void TestReading(HWND Window, IVisual *Red)
{
    static const AnimationStopBehavior Stops[] = { AnimationStopBehavior_LeaveCurrentValue, AnimationStopBehavior_SetToInitialValue,
                                                   AnimationStopBehavior_SetToFinalValue };
    const INT64 Hour = 36000000000, Short = 100000;
    ICompositionPropertySet *Set = NewSet();
    ICompositionScopedBatch *Batch;
    ICompositionAnimation *Animation;
    EventRegistrationToken Token;
    HSTRING Width = Name(L"Size.X"), Key = Name(L"a");
    HRESULT Result;
    UINT i;

    for (i = 0; i < RTL_NUMBER_OF(Stops); i++)
    {
        StopX(Red);
        PutScalar(Set, L"a", 20);
        Animation = Frames(TRUE, 30, 120, Hour, Stops[i]);
        SHOW(Start(Red, L"Size.X", Animation));
        SHOW(Start(Set, L"a", Animation));
        ICompositionAnimation_Release(Animation);
        Show();
        WidthIs(Window, 30);
        Values(Red, Set, 10, 20);
        SHOW(ICompositionObject_StopAnimation(Object(Red), Width));
        SHOW(ICompositionObject_StopAnimation(Object(Set), Key));
        Show();
        WidthIs(Window, Stops[i] == AnimationStopBehavior_SetToFinalValue ? 120 : 30);
        Values(Red, Set, 10, 20);

        StopX(Red);
        Animation = Frames(TRUE, 30, 120, Short, Stops[i]);
        SHOW(ICompositor_CreateScopedBatch(Compositor, CompositionBatchTypes_Animation, &Batch));
        SHOW(ICompositionScopedBatch_add_Completed(Batch, &BatchHandler, &Token));
        SHOW(Start(Red, L"Size.X", Animation));
        SHOW(Start(Set, L"a", Animation));
        ICompositionAnimation_Release(Animation);
        SHOW(ICompositionScopedBatch_End(Batch));
        ok(ICompositionScopedBatch_End(Batch) == E_ILLEGAL_METHOD_CALL, "a batch ended twice\n");
        SHOW(ICompositorController_Commit(Controller));
        WaitBatch();
        ICompositionScopedBatch_Release(Batch);
        Show();
        WidthIs(Window, Stops[i] == AnimationStopBehavior_SetToInitialValue ? 30 : 120);
        Values(Red, Set, Stops[i] == AnimationStopBehavior_SetToInitialValue ? 30 : 120, Stops[i] == AnimationStopBehavior_SetToInitialValue ? 30 : 120);
    }

    /* an animation without frames only ends what ran before it */
    StopX(Red);
    PutScalar(Set, L"a", 20);
    SHOW(Follow(Red, L"Size.X", L"PS.a + 10", Set));
    Show();
    WidthIs(Window, 30);
    Animation = Frames(FALSE, 0, 0, Short, AnimationStopBehavior_LeaveCurrentValue);
    SHOW(Start(Red, L"Size.X", Animation));
    ICompositionAnimation_Release(Animation);
    PutScalar(Set, L"a", 50);
    Show();
    WidthIs(Window, 30);

    /* an expression that reads its own property counts only when another value changes */
    StopX(Red);
    PutScalar(Set, L"a", 20);
    SHOW(Follow(Red, L"Size.X", L"this.CurrentValue + PS.a", Set));
    Show();
    Show();
    WidthIs(Window, 30);
    PutScalar(Set, L"a", 30);
    Show();
    Show();
    WidthIs(Window, 60);
    PutScalar(Set, L"a", 30);
    Show();
    WidthIs(Window, 60);
    ok(ICompositionPropertySet_Release(Set) == 0, "an expression counts as a reference of its property set\n");
    StopX(Red);
    Drop(Key);
    Drop(Width);
}

static void TestTarget(HWND Window, IVisual *Red)
{
    const Vector3 Offset = { 10, 0, 0 };
    const Vector2 Size = { 30, 20 };
    ICompositionPropertySet *Properties = NULL, *Again = NULL;
    HRESULT Result;

    SHOW(IVisual_put_Offset(Red, Offset));
    SHOW(IVisual_put_Size(Red, Size));
    SHOW(Follow(Red, L"Offset.X", L"this.StartingValue + this.Target.Size.X", NULL));
    Show();
    Pixel(Window, 38, 10, WHITE);
    Pixel(Window, 42, 10, RED);

    SHOW(ICompositionObject_get_Properties(Object(Red), &Properties));
    SHOW(ICompositionObject_get_Properties(Object(Red), &Again));
    ok(Properties == Again && Properties, "the properties are %p and %p\n", Properties, Again);
    if (!Properties)
        return;
    ICompositionPropertySet_Release(Again);
    PutScalar(Properties, L"extra", 50);
    SHOW(Follow(Red, L"Offset.X", L"PS.extra * 2", Properties));
    Show();
    Pixel(Window, 98, 10, WHITE);
    Pixel(Window, 102, 10, RED);
    ICompositionPropertySet_Release(Properties);

    /* a number without an end leaves the last value */
    SHOW(Follow(Red, L"Offset.X", L"1 / (this.Target.Size.X - 30)", NULL));
    Show();
    Pixel(Window, 98, 10, WHITE);
    Pixel(Window, 102, 10, RED);
}

static void TestAnimated(HWND Window, IVisual *Red)
{
    const TimeSpan Duration = { 1000000 };
    ICompositionPropertySet *Set = NewSet();
    IScalarKeyFrameAnimation *Frames = NULL;
    ICompositionScopedBatch *Batch = NULL;
    IKeyFrameAnimation *Keys;
    ICompositionAnimation *Animation;
    EventRegistrationToken Token;
    const Vector3 Offset = { 0, 0, 0 };
    HSTRING Key;
    HRESULT Result;

    SHOW(IVisual_put_Offset(Red, Offset));
    PutScalar(Set, L"progress", 0);
    PutScalar(Set, L"width", 100);
    SHOW(Follow(Red, L"Offset.X", L"Lerp(0, PS.width, PS.progress)", Set));
    SHOW(ICompositor_CreateScalarKeyFrameAnimation(Compositor, &Frames));
    SHOW(IScalarKeyFrameAnimation_QueryInterface(Frames, &IID_IKeyFrameAnimation, (void **)&Keys));
    SHOW(IScalarKeyFrameAnimation_QueryInterface(Frames, &IID_ICompositionAnimation, (void **)&Animation));
    SHOW(IScalarKeyFrameAnimation_InsertKeyFrame(Frames, 0.0f, 0.0f));
    Key = Name(L"this.StartingValue + 0.5 * 3");
    SHOW(IKeyFrameAnimation_InsertExpressionKeyFrame(Keys, 1.0f, Key));
    Drop(Key);
    SHOW(IKeyFrameAnimation_put_Duration(Keys, Duration));
    SHOW(ICompositor_CreateScopedBatch(Compositor, CompositionBatchTypes_Animation, &Batch));
    SHOW(ICompositionScopedBatch_add_Completed(Batch, &BatchHandler, &Token));
    SHOW(Start(Set, L"progress", Animation));
    SHOW(ICompositionScopedBatch_End(Batch));
    SHOW(ICompositorController_Commit(Controller));
    WaitBatch();
    SHOW(Flush());
    SHOW(Flush());
    Pixel(Window, 98, 10, WHITE);
    Pixel(Window, 102, 10, RED);

    ICompositionScopedBatch_Release(Batch);
    ICompositionAnimation_Release(Animation);
    IKeyFrameAnimation_Release(Keys);
    IScalarKeyFrameAnimation_Release(Frames);
    ICompositionPropertySet_Release(Set);
}

START_TEST(winrt_expression)
{
    static const WCHAR Class[] = L"Windows.UI.Composition.Core.CompositorController";
    IVisual *Root, *Red, *Green;
    ISpriteVisual *RootSprite, *RedSprite, *GreenSprite;
    DispatcherQueueOptions Options = { sizeof(Options), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE };
    PCREATE_DISPATCHER_QUEUE_CONTROLLER CreateQueue;
    PDISPATCHERQUEUECONTROLLER Queue = NULL;
    PRO_ACTIVATE_INSTANCE Activate;
    PRO_INITIALIZE Initialize;
    IInspectable *Instance = NULL;
    IDesktopWindowTarget *Desktop;
    IVisualCollection *Collection;
    HMODULE Combase = LoadLibraryW(L"combase.dll");
    HSTRING String;
    HRESULT Result;
    HWND Window;

    Initialize = (PRO_INITIALIZE)GetProcAddress(Combase, "RoInitialize");
    Activate = (PRO_ACTIVATE_INSTANCE)GetProcAddress(Combase, "RoActivateInstance");
    Flush = (PDWM_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    CreateQueue = (PCREATE_DISPATCHER_QUEUE_CONTROLLER)GetProcAddress(LoadLibraryW(L"coremessaging.dll"), "CreateDispatcherQueueController");
    if (!CreateQueue || !Initialize || !Activate || !Flush)
    {
        skip("combase, coremessaging or dwmapi lacks an export\n");
        return;
    }
    Initialize(RO_INIT_SINGLETHREADED);
    String = Name(Class);
    Result = Activate(String, &Instance);
    ok(Result == E_ACCESSDENIED, "RoActivateInstance without a dispatcher queue gave %#lx\n", Result);
    ok(Instance == NULL, "RoActivateInstance without a dispatcher queue gave an object\n");
    SHOW(CreateQueue(Options, &Queue));
    Result = Activate(String, &Instance);
    Drop(String);
    ok(Result == S_OK, "RoActivateInstance gave %#lx\n", Result);
    if (FAILED(Result))
        return;
    SHOW(IInspectable_QueryInterface(Instance, &IID_ICompositorController, (void **)&Controller));
    SHOW(ICompositorController_get_Compositor(Controller, &Compositor));
    if (!TestObjects())
    {
        skip("there are no expression animations or property sets\n");
        return;
    }
    TestValues();

    BatchDone = CreateEventW(NULL, FALSE, FALSE, NULL);
    Window = CreateWindowExW(WS_EX_TOPMOST, L"static", NULL, WS_POPUP | WS_VISIBLE, 100, 100, 200, 120, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    UpdateWindow(Window);
    RootSprite = Sprite(&Root, WHITE, 0, 0, 200, 120);
    RedSprite = Sprite(&Red, RED, 0, 0, 10, 10);
    GreenSprite = Sprite(&Green, GREEN, 0, 100, 10, 20);
    Desktop = Target(Window, Root);
    Collection = Children(RootSprite);
    SHOW(IVisualCollection_InsertAtTop(Collection, Red));
    SHOW(IVisualCollection_InsertAtTop(Collection, Green));
    IVisualCollection_Release(Collection);

    TestErrors(Red);
    TestFollow(Window, Red, Green);
    SHOW(IVisual_put_IsVisible(Green, FALSE));
    TestTarget(Window, Red);
    TestAnimated(Window, Red);
    TestFormulas(Window, Red);
    TestReading(Window, Red);

    ISpriteVisual_Release(GreenSprite);
    ISpriteVisual_Release(RedSprite);
    ISpriteVisual_Release(RootSprite);
    IVisual_Release(Root);
    IDesktopWindowTarget_Release(Desktop);
    ok(IVisual_Release(Green) == 0, "the green visual is still in use\n");
    ok(IVisual_Release(Red) == 0, "the red visual is still in use\n");
    DestroyWindow(Window);
    CloseHandle(BatchDone);
    ICompositor_Release(Compositor);
    ICompositorController_Release(Controller);
    IInspectable_Release(Instance);
}
