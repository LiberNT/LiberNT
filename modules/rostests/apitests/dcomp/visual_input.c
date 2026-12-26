/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the mouse input that composition visuals hand to their input sink
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#define WIN32_NO_STATUS
#include <apitest.h>
#include <ntstatus.h>
#include <stdio.h>
#include <winuser.h>
#include <d3d11.h>

#define MESSAGE_TIMEOUT 10000
#define SINK_WINDOWS 2

typedef struct
{
    DWORD Type;
    HWND hWnd;
    ULONGLONG Reserved[5];
} INPUT_SINK_TARGET;

typedef struct
{
    DWORD Size;
    INPUT_SINK_TARGET Targets[5];
    ULONGLONG Last;
} INPUT_SINK_DESC;

static const GUID IID_Device = {0xc37ea93a, 0xe7aa, 0x450d, {0xb1, 0x6f, 0x97, 0x46, 0xcb, 0x04, 0x07, 0xf3}};
static const GUID IID_VisualPartner = {0x2c4eef28, 0x1bc0, 0x4736, {0xb7, 0xdd, 0xb6, 0x26, 0x92, 0xf9, 0xbd, 0x67}};

/* Slots of the composition interfaces, whose declarations are for C++ only */
typedef HRESULT (STDMETHODCALLTYPE *PLAIN_CALL)(void *);
typedef HRESULT (STDMETHODCALLTYPE *OBJECT_CALL)(void *, void *);
typedef HRESULT (STDMETHODCALLTYPE *CREATE_VISUAL)(void *, void *);
typedef HRESULT (STDMETHODCALLTYPE *CREATE_TARGET)(void *, HWND, BOOL, void *);
typedef HRESULT (STDMETHODCALLTYPE *CREATE_SURFACE)(void *, UINT, UINT, DXGI_FORMAT, UINT, void *);
typedef HRESULT (STDMETHODCALLTYPE *BEGIN_DRAW)(void *, const RECT *, REFIID, void *, POINT *);
typedef HRESULT (STDMETHODCALLTYPE *ADD_VISUAL)(void *, void *, BOOL, void *);
typedef HRESULT (STDMETHODCALLTYPE *QUERY_INTERFACE)(void *, REFIID, void *);
typedef HRESULT (STDMETHODCALLTYPE *SET_INPUT)(void *, HANDLE);

#define CALL(Type, Object, Slot, ...) ((Type)(*(void ***)(Object))[Slot])(Object, ##__VA_ARGS__)
#define CALL_FLOAT(Object, Slot, Value) \
    ((HRESULT (STDMETHODCALLTYPE *)(void *, FLOAT))(*(void ***)(Object))[Slot])(Object, Value)
#define CALL_DATA(Object, Slot, Data) \
    ((HRESULT (STDMETHODCALLTYPE *)(void *, const FLOAT *))(*(void ***)(Object))[Slot])(Object, Data)

enum { DeviceCommit = 3, DeviceWait = 4, DeviceCreateTarget = 6, DeviceCreateVisual = 7, DeviceCreateSurface = 8 };
enum { TargetSetRoot = 3 };
enum { SurfaceBeginDraw = 3, SurfaceEndDraw = 4 };
enum { VisualSetOffsetX = 4, VisualSetOffsetY = 6, VisualSetTransform = 8, VisualSetClip = 14, VisualSetContent = 15,
       VisualAdd = 16, VisualRemoveAll = 18, VisualPartnerSetInput = 35 };

static HWND Main, Other, Sinks[SINK_WINDOWS];
static void *Device, *Target, *Root;
static ID3D11Device *D3dDevice;
static ULONG_PTR Serial = 0x4c4e0000;
static NTSTATUS (NTAPI *pCreateSink)(const INPUT_SINK_DESC *, HANDLE *);
static HRESULT (WINAPI *pDwmFlush)(void);
static BOOL (WINAPI *pGetPointerInputTransform)(UINT32, UINT32, INPUT_TRANSFORM *);

typedef struct
{
    HWND Window;
    UINT Message;
    WPARAM wParam;
    LPARAM lParam;
    POINTER_INFO Pointer;
    BOOL HasPointer;
    INPUT_TRANSFORM Transform;
    BOOL HasTransform;
} RECORD;

static RECORD Records[64];
static UINT RecordCount;
static BOOL PassOn = TRUE;
static void (*PointerHandler)(UINT32);

static LRESULT CALLBACK WindowProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    BOOL Pointer = Message >= WM_POINTERUPDATE && Message <= WM_POINTERHWHEEL && Message != WM_POINTERACTIVATE;
    BOOL Mouse = (Message >= WM_MOUSEFIRST && Message <= WM_MOUSELAST) || Message == WM_NCMOUSEMOVE;

    if ((Pointer || Mouse) && RecordCount < ARRAYSIZE(Records) && (GetMessageExtraInfo() == (LPARAM)Serial))
    {
        RECORD *Record = &Records[RecordCount++];

        memset(Record, 0, sizeof(*Record));
        Record->Window = hWnd;
        Record->Message = Message;
        Record->wParam = wParam;
        Record->lParam = lParam;
        if (Pointer)
        {
            Record->HasPointer = GetPointerInfo(GET_POINTERID_WPARAM(wParam), &Record->Pointer);
            Record->HasTransform = pGetPointerInputTransform(GET_POINTERID_WPARAM(wParam), 1, &Record->Transform);
        }
        if (Pointer && PointerHandler)
            PointerHandler(GET_POINTERID_WPARAM(wParam));
        if (Pointer && !PassOn)
            return 0;
    }
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static const char *Name(HWND hWnd)
{
    return hWnd == Main ? "main" : hWnd == Other ? "other" : hWnd == Sinks[0] ? "sink 0" : hWnd == Sinks[1] ? "sink 1" :
           hWnd ? "another window" : "nobody";
}

static BOOL WaitForRecord(UINT Last)
{
    ULONGLONG End = GetTickCount64() + MESSAGE_TIMEOUT, Now;
    MSG Msg;

    while ((Now = GetTickCount64()) < End)
    {
        if (!PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        {
            MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)(End - Now), QS_ALLINPUT);
            continue;
        }
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
        if (RecordCount && (Records[RecordCount - 1].Message == Last || !Last))
            return TRUE;
    }
    return FALSE;
}

/* Injects one event with a number of its own and returns once a message that stands for it has been handled */
static void Inject(int X, int Y, DWORD Flags, DWORD Data, UINT Last)
{
    POINT Pt = { X, Y };
    INPUT Input;

    ClientToScreen(Main, &Pt);
    memset(&Input, 0, sizeof(Input));
    Input.type = INPUT_MOUSE;
    Input.mi.dx = (Pt.x * 65536 + 32768) / GetSystemMetrics(SM_CXSCREEN);
    Input.mi.dy = (Pt.y * 65536 + 32768) / GetSystemMetrics(SM_CYSCREEN);
    Input.mi.mouseData = Data;
    Input.mi.dwFlags = Flags ? Flags : MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    Input.mi.dwExtraInfo = ++Serial;
    RecordCount = 0;
    memset(Records, 0, sizeof(Records));
    ok(SendInput(1, &Input, sizeof(Input)) == 1, "error %lu\n", GetLastError());
    ok(WaitForRecord(Last), "no message %04x for the event with flags %lx at %d,%d\n", Last, Flags, X, Y);
}

static void Commit(void)
{
    HRESULT hr = CALL(PLAIN_CALL, Device, DeviceCommit);

    ok(hr == S_OK, "got 0x%08lx\n", hr);
    CALL(PLAIN_CALL, Device, DeviceWait);
    pDwmFlush();
    pDwmFlush();
}

static void *CreateVisual(UINT Width, UINT Height, FLOAT X, FLOAT Y, DWORD Color)
{
    ID3D11DeviceContext *Context;
    ID3D11Texture2D *Texture;
    void *Visual = NULL, *Surface = NULL;
    D3D11_BOX Box;
    DWORD *Pixels;
    POINT Offset;
    HRESULT hr;
    UINT i;

    CALL(CREATE_VISUAL, Device, DeviceCreateVisual, &Visual);
    hr = CALL(CREATE_SURFACE, Device, DeviceCreateSurface, Width, Height, DXGI_FORMAT_B8G8R8A8_UNORM, 1, &Surface);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(BEGIN_DRAW, Surface, SurfaceBeginDraw, NULL, &IID_ID3D11Texture2D, &Texture, &Offset);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    Pixels = HeapAlloc(GetProcessHeap(), 0, Width * Height * sizeof(*Pixels));
    for (i = 0; i < Width * Height; i++)
        Pixels[i] = Color;
    Box.left = Offset.x;
    Box.top = Offset.y;
    Box.front = 0;
    Box.right = Offset.x + Width;
    Box.bottom = Offset.y + Height;
    Box.back = 1;
    ID3D11Device_GetImmediateContext(D3dDevice, &Context);
    ID3D11DeviceContext_UpdateSubresource(Context, (ID3D11Resource *)Texture, 0, &Box, Pixels, Width * sizeof(*Pixels), 0);
    ID3D11DeviceContext_Release(Context);
    ID3D11Texture2D_Release(Texture);
    HeapFree(GetProcessHeap(), 0, Pixels);
    CALL(PLAIN_CALL, Surface, SurfaceEndDraw);
    CALL(OBJECT_CALL, Visual, VisualSetContent, Surface);
    IUnknown_Release((IUnknown *)Surface);
    CALL_FLOAT(Visual, VisualSetOffsetX, X);
    CALL_FLOAT(Visual, VisualSetOffsetY, Y);
    return Visual;
}

static HANDLE CreateSink(HWND hWnd)
{
    INPUT_SINK_DESC Desc = { sizeof(Desc) };
    HANDLE Sink = NULL;

    Desc.Targets[0].Type = 2;
    Desc.Targets[0].hWnd = hWnd;
    ok(pCreateSink(&Desc, &Sink) == 0, "no input sink\n");
    return Sink;
}

static void Test_SinkSize(void)
{
    static const DWORD Sizes[] = { FIELD_OFFSET(INPUT_SINK_DESC, Targets[4]), sizeof(INPUT_SINK_DESC) };
    union
    {
        INPUT_SINK_DESC Desc;
        BYTE Bytes[sizeof(INPUT_SINK_DESC) + 64];
    } Buffer;
    NTSTATUS Status, Expected;
    HANDLE Sink;
    DWORD Size;

    for (Size = sizeof(DWORD); Size <= sizeof(Buffer); Size += sizeof(DWORD))
    {
        memset(&Buffer, 0, sizeof(Buffer));
        Buffer.Desc.Size = Size;
        Buffer.Desc.Targets[0].Type = 2;
        Buffer.Desc.Targets[0].hWnd = Sinks[0];
        Sink = NULL;
        Expected = sizeof(PVOID) == 8 || Size == Sizes[0] || Size == Sizes[1] ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
        Status = pCreateSink(&Buffer.Desc, &Sink);
        ok(Status == Expected && !Sink == !!Expected, "size %lu: got 0x%08lx, handle %p\n", Size, Status, Sink);
        if (Sink)
            CloseHandle(Sink);
    }
}

static HRESULT SetSinkHandle(void *Visual, HANDLE Sink)
{
    IUnknown *Partner;
    HRESULT hr = CALL(QUERY_INTERFACE, Visual, 0, &IID_VisualPartner, &Partner);

    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (FAILED(hr))
        return hr;
    hr = CALL(SET_INPUT, Partner, VisualPartnerSetInput, Sink);
    IUnknown_Release(Partner);
    return hr;
}

/* Gives the visual a sink of its own for a window, or takes its sink away */
static void SetSink(void *Visual, HWND hWnd)
{
    HANDLE Sink = hWnd ? CreateSink(hWnd) : NULL;
    HRESULT hr = SetSinkHandle(Visual, Sink);

    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (Sink)
        CloseHandle(Sink);
}

static void CheckHit(const char *Case, int X, int Y, HWND Expected)
{
    Inject(5, 390, 0, 0, 0);
    Inject(X, Y, 0, 0, 0);
    ok(Records[0].Window == Expected, "%s at %d,%d: %s got it, not %s\n", Case, X, Y, Name(Records[0].Window), Name(Expected));
}

static void Attach(void *First, void *Second)
{
    CALL(PLAIN_CALL, Root, VisualRemoveAll);
    CALL(ADD_VISUAL, Root, VisualAdd, First, TRUE, NULL);
    if (Second)
        CALL(ADD_VISUAL, Root, VisualAdd, Second, TRUE, First);
    Commit();
}

static void Test_HitTest(void)
{
    static const FLOAT Clip[4] = { 0, 0, 50, 50 }, Wide[4] = { 0, 0, 9999, 9999 };
    static const FLOAT Half[6] = { 0.5f, 0, 0, 0.5f, 0, 0 }, Turn[6] = { 0, 1, -1, 0, 0, 0 }, Flat[6] = { 0 };
    static const FLOAT Identity[6] = { 1, 0, 0, 1, 0, 0 };
    void *A = CreateVisual(200, 200, 50, 50, 0xff0000ff), *B = CreateVisual(100, 100, 150, 150, 0xff00ff00), *Parent;
    void *Clear = CreateVisual(200, 200, 50, 50, 0);

    SetSink(A, Sinks[0]);
    Attach(A, B);
    CheckHit("content with a sink", 60, 60, Sinks[0]);
    CheckHit("beside the visuals", 10, 10, Main);
    CheckHit("content without a sink above", 200, 200, Main);
    CheckHit("content without a sink alone", 249, 249, Main);
    SetSink(B, Sinks[1]);
    Commit();
    CheckHit("content with its own sink above", 200, 200, Sinks[1]);
    CheckHit("first column", 50, 60, Sinks[0]);
    CheckHit("before the first column", 49, 60, Main);
    CheckHit("last column", 249, 60, Sinks[0]);
    CheckHit("behind the last column", 250, 60, Main);
    CALL_FLOAT(A, VisualSetOffsetX, 50.5f);
    Commit();
    CheckHit("half a pixel to the right", 50, 60, Main);
    CheckHit("half a pixel to the right", 51, 60, Sinks[0]);
    CheckHit("half a pixel to the right", 250, 60, Sinks[0]);
    CheckHit("half a pixel to the right", 251, 60, Main);
    CALL_FLOAT(A, VisualSetOffsetX, 50.0f);

    Attach(A, Clear);
    CheckHit("transparent content without a sink above", 60, 60, Main);
    SetSink(Clear, Sinks[1]);
    Commit();
    CheckHit("transparent content with a sink", 60, 60, Sinks[1]);

    Attach(A, NULL);
    CALL_DATA(A, VisualSetClip, Clip);
    Commit();
    CheckHit("inside of the clip", 90, 90, Sinks[0]);
    CheckHit("outside of the clip", 110, 110, Main);
    CALL_DATA(A, VisualSetClip, Wide);
    CALL_DATA(A, VisualSetTransform, Half);
    Commit();
    CheckHit("half the size", 140, 140, Sinks[0]);
    CheckHit("half the size", 160, 160, Main);
    CALL_DATA(A, VisualSetTransform, Turn);
    Commit();
    CheckHit("turned, the old place", 70, 60, Main);
    CheckHit("turned, the new place", 30, 60, Sinks[0]);
    CALL_DATA(A, VisualSetTransform, Flat);
    Commit();
    CheckHit("without any area", 50, 50, Main);
    CALL_DATA(A, VisualSetTransform, Identity);

    CALL(CREATE_VISUAL, Device, DeviceCreateVisual, &Parent);
    CALL(PLAIN_CALL, Root, VisualRemoveAll);
    SetSink(A, NULL);
    CALL(ADD_VISUAL, Parent, VisualAdd, A, TRUE, NULL);
    Attach(Parent, NULL);
    CheckHit("no sink at all", 60, 60, Main);
    SetSink(Parent, Sinks[1]);
    Commit();
    CheckHit("the sink of the parent", 60, 60, Sinks[1]);
    CheckHit("the sink of the parent, no content", 20, 20, Main);
    SetSink(A, Sinks[0]);
    Commit();
    CheckHit("the sink of the child", 60, 60, Sinks[0]);
    CALL(PLAIN_CALL, Parent, VisualRemoveAll);
    Commit();
    CheckHit("a sink without content", 60, 60, Main);
    SetSink(A, NULL);
    SetSink(Root, Sinks[0]);
    Attach(A, NULL);
    CheckHit("the sink of the root", 60, 60, Sinks[0]);
    CheckHit("the sink of the root, no content", 20, 20, Main);
    SetSink(Root, NULL);

    IUnknown_Release((IUnknown *)Parent);
    IUnknown_Release((IUnknown *)Clear);
    IUnknown_Release((IUnknown *)B);
    IUnknown_Release((IUnknown *)A);
}

static void Test_SinkOwner(void)
{
    void *A = CreateVisual(100, 100, 50, 50, 0xff0000ff), *B = CreateVisual(100, 100, 200, 50, 0xff00ff00);
    HANDLE Sink = CreateSink(Sinks[0]);
    HRESULT hr;

    Attach(A, B);
    hr = SetSinkHandle(A, Sink);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = SetSinkHandle(B, Sink);
    ok(hr == E_FAIL, "got 0x%08lx for a second visual\n", hr);
    hr = SetSinkHandle(A, Sink);
    ok(hr == S_OK, "got 0x%08lx for the same visual\n", hr);
    Commit();
    CheckHit("the visual with the sink", 60, 60, Sinks[0]);
    CheckHit("the visual that was refused", 210, 60, Main);
    hr = SetSinkHandle(A, NULL);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = SetSinkHandle(B, Sink);
    ok(hr == S_OK, "got 0x%08lx after the first visual gave it up\n", hr);
    Commit();
    CheckHit("the visual without a sink", 60, 60, Main);
    CheckHit("the next visual with the sink", 210, 60, Sinks[0]);
    hr = SetSinkHandle(A, (HANDLE)(ULONG_PTR)0x1234);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_HANDLE), "got 0x%08lx for a bad handle\n", hr);
    CloseHandle(Sink);
    Commit();
    CheckHit("after the handle was closed", 211, 60, Sinks[0]);
    CALL(PLAIN_CALL, Root, VisualRemoveAll);
    Commit();
    CheckHit("after the visuals were removed", 210, 60, Main);
    IUnknown_Release((IUnknown *)B);
    IUnknown_Release((IUnknown *)A);
}

static void CheckMouse(int Line, HWND Window, UINT Message, WPARAM wParam, int X, int Y)
{
    POINT Pt = { X, Y };

    ClientToScreen(Main, &Pt);
    if (Message != WM_MOUSEWHEEL && Message != WM_MOUSEHWHEEL)
        ScreenToClient(Window, &Pt);
    ok_(__FILE__, Line)(RecordCount == 1, "%u messages\n", RecordCount);
    ok_(__FILE__, Line)(Records[0].Window == Window && Records[0].Message == Message, "%s got %x\n", Name(Records[0].Window),
                        Records[0].Message);
    ok_(__FILE__, Line)(Records[0].wParam == wParam, "got wParam %Ix\n", Records[0].wParam);
    ok_(__FILE__, Line)(Records[0].lParam == MAKELPARAM(Pt.x, Pt.y), "got lParam %Ix, not %Ix\n", (UINT_PTR)Records[0].lParam,
                        (UINT_PTR)MAKELPARAM(Pt.x, Pt.y));
}

static void Test_MouseMessages(void)
{
    void *A = CreateVisual(200, 200, 50, 50, 0xff0000ff);

    SetSink(A, Sinks[0]);
    Attach(A, NULL);
    Inject(5, 390, 0, 0, 0);
    Inject(70, 80, 0, 0, 0);
    CheckMouse(__LINE__, Sinks[0], WM_MOUSEMOVE, 0, 70, 80);
    Inject(70, 80, MOUSEEVENTF_LEFTDOWN, 0, 0);
    CheckMouse(__LINE__, Sinks[0], WM_LBUTTONDOWN, MK_LBUTTON, 70, 80);
    Inject(300, 310, 0, 0, 0);
    CheckMouse(__LINE__, Sinks[0], WM_MOUSEMOVE, MK_LBUTTON, 300, 310);
    Inject(300, 310, MOUSEEVENTF_RIGHTDOWN, 0, 0);
    CheckMouse(__LINE__, Sinks[0], WM_RBUTTONDOWN, MK_LBUTTON | MK_RBUTTON, 300, 310);
    Inject(300, 310, MOUSEEVENTF_LEFTUP, 0, 0);
    CheckMouse(__LINE__, Sinks[0], WM_LBUTTONUP, MK_RBUTTON, 300, 310);
    Inject(300, 310, MOUSEEVENTF_RIGHTUP, 0, 0);
    CheckMouse(__LINE__, Sinks[0], WM_RBUTTONUP, 0, 300, 310);
    ok(GetForegroundWindow() == Main, "the foreground window is %s\n", Name(GetForegroundWindow()));
    Inject(301, 310, 0, 0, 0);
    ok(Records[0].Window == Main, "%s got the mouse after the last button\n", Name(Records[0].Window));
    Inject(90, 90, 0, 0, 0);
    Inject(90, 90, MOUSEEVENTF_WHEEL, WHEEL_DELTA, 0);
    CheckMouse(__LINE__, Sinks[0], WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 90, 90);
    Inject(90, 90, MOUSEEVENTF_XDOWN, XBUTTON2, 0);
    CheckMouse(__LINE__, Sinks[0], WM_XBUTTONDOWN, MAKEWPARAM(MK_XBUTTON2, XBUTTON2), 90, 90);
    Inject(90, 90, MOUSEEVENTF_XUP, XBUTTON2, 0);
    CheckMouse(__LINE__, Sinks[0], WM_XBUTTONUP, MAKEWPARAM(0, XBUTTON2), 90, 90);

    SetCapture(Main);
    Inject(95, 95, 0, 0, 0);
    ok(Records[0].Window == Main, "%s got the captured mouse\n", Name(Records[0].Window));
    ReleaseCapture();
    Inject(96, 96, 0, 0, 0);
    ok(Records[0].Window == Sinks[0], "%s got the mouse after the capture\n", Name(Records[0].Window));
    IUnknown_Release((IUnknown *)A);
}

static void CheckPointer(int Line, HWND Window, UINT Message, POINTER_FLAGS Flags, POINTER_BUTTON_CHANGE_TYPE Change,
                         DWORD Keys, int Data, int X, int Y)
{
    const RECORD *Record = &Records[0];
    POINT Pt = { X, Y };

    ClientToScreen(Main, &Pt);
    ok_(__FILE__, Line)(Record->Window == Window && Record->Message == Message, "%s got %x\n", Name(Record->Window),
                        Record->Message);
    ok_(__FILE__, Line)(Record->lParam == MAKELPARAM(Pt.x, Pt.y), "got lParam %Ix\n", (UINT_PTR)Record->lParam);
    ok_(__FILE__, Line)(GET_POINTERID_WPARAM(Record->wParam) == 1, "got pointer %u\n", GET_POINTERID_WPARAM(Record->wParam));
    ok_(__FILE__, Line)((SHORT)HIWORD(Record->wParam) == (SHORT)(Data ? Data : LOWORD(Flags)), "got wParam %Ix\n", Record->wParam);
    ok_(__FILE__, Line)(Record->HasPointer, "no pointer information\n");
    ok_(__FILE__, Line)(Record->Pointer.pointerType == PT_MOUSE, "got type %d\n", (int)Record->Pointer.pointerType);
    ok_(__FILE__, Line)(Record->Pointer.pointerFlags == Flags, "got flags %lx\n", (ULONG)Record->Pointer.pointerFlags);
    ok_(__FILE__, Line)(Record->Pointer.ButtonChangeType == Change, "got change %d\n", Record->Pointer.ButtonChangeType);
    ok_(__FILE__, Line)(Record->Pointer.dwKeyStates == Keys, "got keys %lx\n", Record->Pointer.dwKeyStates);
    ok_(__FILE__, Line)(Record->Pointer.InputData == Data, "got data %d\n", (int)Record->Pointer.InputData);
    ok_(__FILE__, Line)(Record->Pointer.hwndTarget == Window, "got target %s\n", Name(Record->Pointer.hwndTarget));
    ok_(__FILE__, Line)(Record->Pointer.ptPixelLocation.x == Pt.x && Record->Pointer.ptPixelLocation.y == Pt.y, "got %ld,%ld\n",
                        Record->Pointer.ptPixelLocation.x, Record->Pointer.ptPixelLocation.y);
    ok_(__FILE__, Line)(Record->Pointer.historyCount == 1, "got %u entries\n", Record->Pointer.historyCount);
}

static void Test_PointerMessages(void)
{
    const POINTER_FLAGS Common = POINTER_FLAG_INRANGE | POINTER_FLAG_PRIMARY | POINTER_FLAG_HASTRANSFORM;
    static const FLOAT Matrix[6] = { 2, 0, 0, 0.5f, 3, 4 };
    void *A = CreateVisual(100, 200, 50, 50, 0xff0000ff);
    INPUT_TRANSFORM *Transform = &Records[0].Transform;
    POINT Origin = { 0, 0 };

    SetSink(A, Sinks[0]);
    CALL_DATA(A, VisualSetTransform, Matrix);
    Attach(A, NULL);
    ClientToScreen(Main, &Origin);
    PassOn = FALSE;
    Inject(5, 390, 0, 0, 0);
    Inject(70, 80, 0, 0, 0);
    CheckPointer(__LINE__, Sinks[0], WM_POINTERUPDATE, Common | POINTER_FLAG_UPDATE, POINTER_CHANGE_NONE, 0, 0, 70, 80);
    ok(Records[0].HasTransform, "no transform\n");
    ok(Transform->_11 == 2 && Transform->_12 == 0 && Transform->_21 == 0 && Transform->_22 == 0.5f, "got %g %g %g %g\n",
       Transform->_11, Transform->_12, Transform->_21, Transform->_22);
    ok(Transform->_41 == Origin.x + 53 && Transform->_42 == Origin.y + 54, "got %g,%g\n", Transform->_41, Transform->_42);
    ok(Transform->_33 == 1 && Transform->_44 == 1 && Transform->_14 == 0 && Transform->_24 == 0, "got %g %g %g %g\n",
       Transform->_33, Transform->_44, Transform->_14, Transform->_24);
    Inject(70, 80, MOUSEEVENTF_LEFTDOWN, 0, 0);
    CheckPointer(__LINE__, Sinks[0], WM_POINTERDOWN, Common | POINTER_FLAG_DOWN | POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON,
                 POINTER_CHANGE_FIRSTBUTTON_DOWN, MK_LBUTTON, 0, 70, 80);
    Inject(300, 310, 0, 0, 0);
    CheckPointer(__LINE__, Sinks[0], WM_POINTERUPDATE, Common | POINTER_FLAG_UPDATE | POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON,
                 POINTER_CHANGE_NONE, MK_LBUTTON, 0, 300, 310);
    Inject(300, 310, MOUSEEVENTF_RIGHTDOWN, 0, 0);
    CheckPointer(__LINE__, Sinks[0], WM_POINTERUPDATE, Common | POINTER_FLAG_UPDATE | POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON |
                 POINTER_FLAG_SECONDBUTTON, POINTER_CHANGE_SECONDBUTTON_DOWN, MK_LBUTTON | MK_RBUTTON, 0, 300, 310);
    Inject(300, 310, MOUSEEVENTF_LEFTUP, 0, 0);
    CheckPointer(__LINE__, Sinks[0], WM_POINTERUPDATE, Common | POINTER_FLAG_UPDATE | POINTER_FLAG_INCONTACT | POINTER_FLAG_SECONDBUTTON,
                 POINTER_CHANGE_FIRSTBUTTON_UP, MK_RBUTTON, 0, 300, 310);
    Inject(300, 310, MOUSEEVENTF_RIGHTUP, 0, 0);
    CheckPointer(__LINE__, Sinks[0], WM_POINTERUP, Common | POINTER_FLAG_UP, POINTER_CHANGE_SECONDBUTTON_UP, 0, 0, 300, 310);
    Inject(71, 80, 0, 0, WM_POINTERUPDATE);
    Inject(71, 80, MOUSEEVENTF_WHEEL, (DWORD)-WHEEL_DELTA, 0);
    CheckPointer(__LINE__, Sinks[0], WM_POINTERWHEEL, Common | POINTER_FLAG_WHEEL, POINTER_CHANGE_NONE, 0, -WHEEL_DELTA, 71, 80);

    PassOn = TRUE;
    Inject(72, 81, 0, 0, WM_MOUSEMOVE);
    ok(RecordCount == 2 && Records[0].Message == WM_POINTERUPDATE, "%u messages, the first is %x\n", RecordCount, Records[0].Message);
    ok(Records[1].Window == Sinks[0], "%s got the promoted message\n", Name(Records[1].Window));
    Inject(72, 81, MOUSEEVENTF_LEFTDOWN, 0, WM_LBUTTONDOWN);
    ok(RecordCount == 2 && Records[0].Message == WM_POINTERDOWN && (Records[0].Pointer.pointerFlags & POINTER_FLAG_PRIMARY),
       "%u messages, the first is %x with flags %lx\n", RecordCount, Records[0].Message, (ULONG)Records[0].Pointer.pointerFlags);
    Inject(72, 81, MOUSEEVENTF_LEFTUP, 0, WM_LBUTTONUP);
    ok(RecordCount == 2 && Records[0].Message == WM_POINTERUP && !(Records[0].Pointer.pointerFlags & POINTER_FLAG_PRIMARY),
       "%u messages, the first is %x with flags %lx\n", RecordCount, Records[0].Message, (ULONG)Records[0].Pointer.pointerFlags);
    IUnknown_Release((IUnknown *)A);
}

/* A query without a buffer tells what there is, one with a buffer for nothing is refused */
static void CheckQueries(UINT32 Id)
{
    static const char *const Kinds[] = { "Info", "TouchInfo", "PenInfo" };
    static const DWORD Sizes[] = { sizeof(POINTER_INFO), sizeof(POINTER_TOUCH_INFO), sizeof(POINTER_PEN_INFO) };
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    BOOL (WINAPI *pGetOne)(UINT32, void *), (WINAPI *pGetFrame)(UINT32, UINT32 *, void *);
    BOOL (WINAPI *pGetHistory)(UINT32, UINT32 *, void *), (WINAPI *pGetFrameHistory)(UINT32, UINT32 *, UINT32 *, void *);
    BOOL (WINAPI *pGetCursorId)(UINT32, UINT32 *), (WINAPI *pSkip)(UINT32);
    INPUT_TRANSFORM Transforms[3];
    POINTER_INPUT_TYPE Type;
    UINT32 Count, Entries, i, Entry, Pointer, Buffered;
    BYTE Buffer[1024];
    char Function[64];
    POINTER_INFO *Info = (POINTER_INFO *)Buffer;
    BOOL Ret, Valid;

    for (i = 0; i < ARRAYSIZE(Kinds); i++)
    {
        sprintf(Function, "GetPointer%s", Kinds[i]);
        pGetOne = (void *)GetProcAddress(User32, Function);
        sprintf(Function, "GetPointerFrame%s", Kinds[i]);
        pGetFrame = (void *)GetProcAddress(User32, Function);
        sprintf(Function, "GetPointer%sHistory", Kinds[i]);
        pGetHistory = (void *)GetProcAddress(User32, Function);
        sprintf(Function, "GetPointerFrame%sHistory", Kinds[i]);
        pGetFrameHistory = (void *)GetProcAddress(User32, Function);
        ok(pGetOne && pGetFrame && pGetHistory && pGetFrameHistory, "functions for %s are missing\n", Kinds[i]);
        if (!pGetOne || !pGetFrame || !pGetHistory || !pGetFrameHistory)
            continue;

        memset(Buffer, 0xcc, sizeof(Buffer));
        Ret = pGetOne(Id, Buffer);
        ok(Ret && Info->pointerType == PT_MOUSE && Info->pointerId == Id, "%s: got %d, type %d\n", Kinds[i], Ret, (int)Info->pointerType);
        ok(Buffer[Sizes[i]] == 0xcc, "%s: wrote behind the buffer\n", Kinds[i]);
        SetLastError(0xdeadbeef);
        ok(!pGetOne(Id, NULL) && GetLastError() == ERROR_INVALID_PARAMETER, "%s: error %lu\n", Kinds[i], GetLastError());

        for (Pointer = 0; Pointer < 4; Pointer++)
        {
            for (Buffered = 0; Buffered < 2; Buffered++)
            {
                Valid = !Buffered || Pointer;
                Count = Pointer;
                memset(Buffer, 0xcc, sizeof(Buffer));
                SetLastError(0xdeadbeef);
                Ret = pGetFrame(Id, &Count, Buffered ? Buffer : NULL);
                ok(Ret == Valid && Count == (Valid ? 1 : 0) && GetLastError() == (Valid ? 0xdeadbeef : ERROR_INVALID_PARAMETER),
                   "frame %s of %u, buffer %u: got %d, count %u, error %lu\n", Kinds[i], Pointer, Buffered, Ret, Count, GetLastError());
                ok(!Buffered || !Valid || Info->pointerType == PT_MOUSE, "got type %d\n", (int)Info->pointerType);
                Count = Pointer;
                SetLastError(0xdeadbeef);
                Ret = pGetHistory(Id, &Count, Buffered ? Buffer : NULL);
                ok(Ret == Valid && Count == (Valid ? 1 : 0) && GetLastError() == (Valid ? 0xdeadbeef : ERROR_INVALID_PARAMETER),
                   "history %s of %u, buffer %u: got %d, count %u, error %lu\n", Kinds[i], Pointer, Buffered, Ret, Count, GetLastError());
                for (Entry = 0; Entry < 3; Entry++)
                {
                    Valid = !Buffered || (Pointer && Entry);
                    Entries = Entry;
                    Count = Pointer;
                    Ret = pGetFrameHistory(Id, &Entries, &Count, Buffered ? Buffer : NULL);
                    ok(Ret == Valid && Entries == (Valid ? 1 : Entry) && Count == (Valid ? 1 : Pointer),
                       "frame history %s of %u x %u, buffer %u: got %d, %u x %u\n", Kinds[i], Entry, Pointer, Buffered, Ret, Entries, Count);
                }
            }
        }
        Count = 1;
        ok(!pGetFrame(Id, NULL, Buffer) && !pGetFrame(77, &Count, NULL) && !pGetFrame(0, &Count, NULL), "%s: bad arguments work\n", Kinds[i]);
    }

    ok(GetPointerType(Id, &Type) && Type == PT_MOUSE, "got type %d\n", (int)Type);
    ok(!GetPointerType(77, &Type) && GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
    for (Count = 0; Count < 4; Count++)
    {
        SetLastError(0xdeadbeef);
        Ret = pGetPointerInputTransform(Id, Count, Transforms);
        ok(Ret == (Count == 1) && GetLastError() == (Count == 1 ? 0xdeadbeef : ERROR_INVALID_PARAMETER),
           "%u transforms: got %d, error %lu\n", Count, Ret, GetLastError());
    }
    ok(!pGetPointerInputTransform(Id, 1, NULL) && !pGetPointerInputTransform(77, 1, Transforms), "bad arguments work\n");

    pGetCursorId = (void *)GetProcAddress(User32, "GetPointerCursorId");
    ok(pGetCursorId != NULL, "GetPointerCursorId is missing\n");
    if (pGetCursorId)
    {
        Count = 0xcc;
        SetLastError(0xdeadbeef);
        ok(!pGetCursorId(Id, &Count) && Count == 0xcc && GetLastError() == ERROR_INVALID_PARAMETER, "got %u, error %lu\n", Count,
           GetLastError());
    }
    pSkip = (void *)GetProcAddress(User32, "SkipPointerFrameMessages");
    ok(pSkip(Id), "error %lu\n", GetLastError());
    ok(!pSkip(77) && GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
}

static void Test_PointerQueries(void)
{
    void *A = CreateVisual(200, 200, 50, 50, 0xff0000ff);

    SetSink(A, Sinks[0]);
    Attach(A, NULL);
    PassOn = FALSE;
    Inject(5, 390, 0, 0, 0);
    PointerHandler = CheckQueries;
    Inject(75, 85, 0, 0, 0);
    PointerHandler = NULL;
    ok(Records[0].Window == Sinks[0], "%s got it\n", Name(Records[0].Window));
    PassOn = TRUE;
    IUnknown_Release((IUnknown *)A);
}

static void RunTests(void)
{
    HRESULT (WINAPI *pCreateDevice)(IDXGIDevice *, REFIID, void **);
    BOOL (WINAPI *pEnableMouseInPointer)(BOOL);
    IDXGIDevice *Dxgi;
    HRESULT hr;

    pCreateDevice = (void *)GetProcAddress(LoadLibraryW(L"dcomp.dll"), "DCompositionCreateDevice");
    pEnableMouseInPointer = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "EnableMouseInPointer");
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &D3dDevice,
                           NULL, NULL);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    ID3D11Device_QueryInterface(D3dDevice, &IID_IDXGIDevice, (void **)&Dxgi);
    hr = pCreateDevice(Dxgi, &IID_Device, &Device);
    IDXGIDevice_Release(Dxgi);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = CALL(CREATE_TARGET, Device, DeviceCreateTarget, Main, TRUE, &Target);
        if (SUCCEEDED(hr))
            hr = CALL(CREATE_VISUAL, Device, DeviceCreateVisual, &Root);
        if (SUCCEEDED(hr))
            hr = CALL(OBJECT_CALL, Target, TargetSetRoot, Root);
        ok(hr == S_OK, "no target with a root visual, got 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            Test_HitTest();
            Test_SinkOwner();
            Test_MouseMessages();
            pEnableMouseInPointer(TRUE);
            Test_PointerMessages();
            Test_PointerQueries();
        }

        if (Root)
            IUnknown_Release((IUnknown *)Root);
        if (Target)
            IUnknown_Release((IUnknown *)Target);
        IUnknown_Release((IUnknown *)Device);
    }
    ID3D11Device_Release(D3dDevice);
}

START_TEST(visual_input)
{
    WNDCLASSW Class = { 0 };
    HANDLE Sink;
    UINT i;

    pCreateSink = (void *)GetProcAddress(LoadLibraryW(L"win32u.dll"), "NtCreateCompositionInputSink");
    pDwmFlush = (void *)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    pGetPointerInputTransform = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetPointerInputTransform");
    ok(pCreateSink != NULL, "NtCreateCompositionInputSink is missing\n");
    if (!pCreateSink)
        return;

    Class.lpfnWndProc = WindowProc;
    Class.lpszClassName = L"visual_input";
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassW(&Class);
    Other = CreateWindowExW(WS_EX_TOPMOST, L"visual_input", NULL, WS_POPUP | WS_VISIBLE, 500, 20, 100, 100, NULL, NULL, NULL, NULL);
    Main = CreateWindowExW(WS_EX_TOPMOST, L"visual_input", NULL, WS_POPUP | WS_VISIBLE, 40, 40, 400, 400, NULL, NULL, NULL, NULL);
    for (i = 0; i < SINK_WINDOWS; i++)
        Sinks[i] = CreateWindowExW(0, L"visual_input", NULL, 0, 0, 0, 9, 9, HWND_MESSAGE, NULL, NULL, NULL);

    Test_SinkSize();
    Sink = CreateSink(Sinks[0]);
    if (Sink)
    {
        CloseHandle(Sink);
        RunTests();
    }

    for (i = 0; i < SINK_WINDOWS; i++)
        DestroyWindow(Sinks[i]);
    DestroyWindow(Main);
    DestroyWindow(Other);
}
