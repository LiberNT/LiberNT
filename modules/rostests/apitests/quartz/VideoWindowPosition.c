/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test where the video window goes when it has an owner
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <dshow.h>
#include "testpin.h"

static BOOL CALLBACK
FindVideoWindow(HWND Window, LPARAM Param)
{
    WCHAR Title[32];

    GetWindowTextW(Window, Title, ARRAYSIZE(Title));
    if (wcscmp(Title, L"ActiveMovie Window"))
        return TRUE;
    *(HWND *)Param = Window;
    return FALSE;
}

static BOOL
SetOwner(PCSTR Renderer, PCSTR Owner, IVideoWindow *VideoWindow, HWND Window, HWND Parent)
{
    HRESULT hr = IVideoWindow_put_Owner(VideoWindow, (OAHWND)Parent);
    HWND Expected = Parent ? Parent : GetDesktopWindow(), Found = GetAncestor(Window, GA_PARENT);
    BOOL Child = (GetWindowLongW(Window, GWL_STYLE) & WS_CHILD) != 0;
    BOOL Ready = hr == S_OK && Found == Expected && Child == (Parent != NULL);

    ok(Ready, "%s, %s: put_Owner returned 0x%08lx, parent %p, expected %p, child %d\n",
       Renderer, Owner, hr, Found, Expected, Child);
    return Ready;
}

static void
CheckPosition(PCSTR Renderer, PCSTR Owner, PCSTR Call, IVideoWindow *VideoWindow, HWND Window, HRESULT Result,
              LONG Left, LONG Top, LONG Width, LONG Height)
{
    LONG X = 0, Y = 0;
    RECT Screen, Rect;

    ok(Result == S_OK, "%s, %s, %s returned 0x%08lx\n", Renderer, Owner, Call, Result);
    if (!GetWindowRect(Window, &Screen))
    {
        ok(FALSE, "%s, %s, %s: the window is gone\n", Renderer, Owner, Call);
        return;
    }
    Rect = Screen;
    MapWindowPoints(NULL, GetAncestor(Window, GA_PARENT), (POINT *)&Rect, 2);
    ok(Rect.left == Left && Rect.top == Top && Rect.right - Rect.left == Width && Rect.bottom - Rect.top == Height,
       "%s, %s, %s: the window is at %ld,%ld %ldx%ld, expected %ld,%ld %ldx%ld\n", Renderer, Owner, Call,
       Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top, Left, Top, Width, Height);
    ok(IVideoWindow_get_Left(VideoWindow, &X) == S_OK && IVideoWindow_get_Top(VideoWindow, &Y) == S_OK,
       "%s, %s, %s: no position\n", Renderer, Owner, Call);
    ok(X == Screen.left && Y == Screen.top, "%s, %s, %s: got %ld,%ld, expected %ld,%ld\n",
       Renderer, Owner, Call, X, Y, Screen.left, Screen.top);
}

#define CHECK(Call, ...) CheckPosition(Renderer, Owner, #Call, VideoWindow, Window, IVideoWindow_##Call, __VA_ARGS__)
static void
TestMoves(PCSTR Renderer, PCSTR Owner, IVideoWindow *VideoWindow, HWND Window)
{
    CHECK(SetWindowPosition(VideoWindow, 10, 20, 300, 200), 10, 20, 300, 200);
    CHECK(put_Left(VideoWindow, 50), 50, 20, 300, 200);
    CHECK(put_Top(VideoWindow, 60), 50, 60, 300, 200);
    CHECK(put_Width(VideoWindow, 250), 50, 60, 250, 200);
    CHECK(put_Height(VideoWindow, 150), 50, 60, 250, 150);
    CHECK(put_Top(VideoWindow, -25), 50, -25, 250, 150);
    CHECK(put_Left(VideoWindow, -15), -15, -25, 250, 150);
}

static void
TestMovesWithoutChildStyle(PCSTR Renderer, PCSTR Owner, IVideoWindow *VideoWindow, HWND Window, HWND Parent, LONG Style)
{
    HRESULT hr = IVideoWindow_put_WindowStyle(VideoWindow, Style);
    BOOL Ready = hr == S_OK && GetAncestor(Window, GA_PARENT) == Parent && !(GetWindowLongW(Window, GWL_STYLE) & WS_CHILD);
    POINT Origin = { 0, 0 };

    ok(Ready, "%s, %s: put_WindowStyle returned 0x%08lx, parent %p, style 0x%08lx\n", Renderer, Owner, hr,
       GetAncestor(Window, GA_PARENT), GetWindowLongW(Window, GWL_STYLE));
    if (!Ready)
        return;
    MapWindowPoints(Parent, NULL, &Origin, 1);
    CHECK(SetWindowPosition(VideoWindow, 10, 20, 300, 200), 10, 20, 300, 200);
    CHECK(put_Left(VideoWindow, 50), 50, Origin.y + 20, 300, 200);
    CHECK(put_Top(VideoWindow, 60), Origin.x + 50, 60, 300, 200);
}
#undef CHECK

static void
TestRenderer(PCSTR Name, REFCLSID Clsid, HWND Parent, HWND MirroredParent)
{
    VIDEOINFOHEADER Format = { { 0 } };
    AM_MEDIA_TYPE Type = { { 0 } };
    IVideoWindow *VideoWindow = NULL;
    IBaseFilter *Filter = NULL;
    HWND Window = NULL;
    IPin *Sink = NULL;
    HRESULT hr;

    hr = CoCreateInstance(Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IBaseFilter, (void **)&Filter);
    if (hr == REGDB_E_CLASSNOTREG)
    {
        skip("%s is not available\n", Name);
        return;
    }
    ok(hr == S_OK, "%s: CoCreateInstance returned 0x%08lx\n", Name, hr);
    if (hr != S_OK)
        return;
    hr = IBaseFilter_QueryInterface(Filter, &IID_IVideoWindow, (void **)&VideoWindow);
    ok(hr == S_OK, "%s: QueryInterface returned 0x%08lx\n", Name, hr);
    if (hr != S_OK)
        goto ReleaseFilter;
    Sink = FindPin(Filter, PINDIR_INPUT);
    ok(Sink != NULL, "%s: there is no input pin\n", Name);
    if (!Sink)
        goto ReleaseVideoWindow;

    Format.bmiHeader.biSize = sizeof(Format.bmiHeader);
    Format.bmiHeader.biWidth = 320;
    Format.bmiHeader.biHeight = 240;
    Format.bmiHeader.biPlanes = 1;
    Format.bmiHeader.biBitCount = 32;
    Format.bmiHeader.biCompression = BI_RGB;
    Format.bmiHeader.biSizeImage = 320 * 240 * 4;
    Type.majortype = MEDIATYPE_Video;
    Type.subtype = MEDIASUBTYPE_RGB32;
    Type.bFixedSizeSamples = TRUE;
    Type.lSampleSize = Format.bmiHeader.biSizeImage;
    Type.formattype = FORMAT_VideoInfo;
    Type.cbFormat = sizeof(Format);
    Type.pbFormat = (PBYTE)&Format;
    hr = IPin_ReceiveConnection(Sink, &TestOutputPin, &Type);
    ok(hr == S_OK, "%s: ReceiveConnection returned 0x%08lx\n", Name, hr);
    if (hr != S_OK)
        goto ReleasePin;
    EnumThreadWindows(GetCurrentThreadId(), FindVideoWindow, (LPARAM)&Window);
    ok(Window != NULL, "%s: there is no video window\n", Name);
    if (!Window)
        goto Disconnect;

    TestMoves(Name, "no owner", VideoWindow, Window);
    if (!SetOwner(Name, "owner", VideoWindow, Window, Parent))
        goto Disconnect;
    TestMoves(Name, "owner", VideoWindow, Window);
    if (!SetOwner(Name, "mirrored owner", VideoWindow, Window, MirroredParent))
        goto Disconnect;
    TestMoves(Name, "mirrored owner", VideoWindow, Window);
    if (!SetOwner(Name, "owner removed", VideoWindow, Window, NULL))
        goto Disconnect;
    TestMoves(Name, "owner removed", VideoWindow, Window);
    if (!SetOwner(Name, "owner again", VideoWindow, Window, Parent))
        goto Disconnect;
    TestMovesWithoutChildStyle(Name, "owner and WS_POPUP", VideoWindow, Window, Parent, WS_POPUP);
    TestMovesWithoutChildStyle(Name, "owner and WS_OVERLAPPED", VideoWindow, Window, Parent, WS_OVERLAPPED);
    SetOwner(Name, "owner removed again", VideoWindow, Window, NULL);

Disconnect:
    IPin_Disconnect(Sink);
ReleasePin:
    IPin_Release(Sink);
ReleaseVideoWindow:
    IVideoWindow_Release(VideoWindow);
ReleaseFilter:
    IBaseFilter_Release(Filter);
}

START_TEST(VideoWindowPosition)
{
    HWND Top, Parent = NULL, MirroredParent = NULL;
    BOOL Ready;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    Top = CreateWindowExW(0, L"static", L"top", WS_POPUP | WS_VISIBLE, 100, 90, 800, 500, NULL, NULL, NULL, NULL);
    if (Top)
    {
        Parent = CreateWindowExW(0, L"static", L"parent", WS_CHILD | WS_VISIBLE, 200, 50, 500, 400, Top, NULL, NULL, NULL);
        MirroredParent = CreateWindowExW(WS_EX_LAYOUTRTL, L"static", L"mirrored", WS_CHILD | WS_VISIBLE, 200, 50, 500, 400,
                                         Top, NULL, NULL, NULL);
    }
    Ready = Parent && MirroredParent && (GetWindowLongW(MirroredParent, GWL_EXSTYLE) & WS_EX_LAYOUTRTL);
    ok(Ready, "No parent windows: top %p, parent %p, mirrored parent %p\n", Top, Parent, MirroredParent);
    if (Ready)
    {
        TestRenderer("Video Renderer", &CLSID_VideoRenderer, Parent, MirroredParent);
        TestRenderer("VMR-7", &CLSID_VideoMixingRenderer, Parent, MirroredParent);
        TestRenderer("VMR-9", &CLSID_VideoMixingRenderer9, Parent, MirroredParent);
    }
    if (Top)
        DestroyWindow(Top);
    CoUninitialize();
}
