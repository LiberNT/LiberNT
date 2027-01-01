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

static void
CheckPosition(PCSTR Renderer, PCSTR Owner, PCSTR Call, IVideoWindow *VideoWindow, HWND Window, HRESULT Result,
              LONG Left, LONG Top, LONG Width, LONG Height)
{
    LONG X = 0, Y = 0;
    RECT Screen, Rect;

    ok(Result == S_OK, "%s, %s, %s returned 0x%08lx\n", Renderer, Owner, Call, Result);
    GetWindowRect(Window, &Screen);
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
    POINT Origin = { 0, 0 };

    ok(IVideoWindow_put_WindowStyle(VideoWindow, Style) == S_OK, "%s, %s: put_WindowStyle failed\n", Renderer, Owner);
    ok(GetAncestor(Window, GA_PARENT) == Parent, "%s, %s: the parent changed\n", Renderer, Owner);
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
    IVideoWindow *VideoWindow;
    IBaseFilter *Filter;
    HWND Window = NULL;
    IPin *Sink;
    HRESULT hr;

    hr = CoCreateInstance(Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IBaseFilter, (void **)&Filter);
    if (FAILED(hr))
    {
        skip("%s is not available, 0x%08lx\n", Name, hr);
        return;
    }
    hr = IBaseFilter_QueryInterface(Filter, &IID_IVideoWindow, (void **)&VideoWindow);
    ok(hr == S_OK, "%s: QueryInterface returned 0x%08lx\n", Name, hr);
    Sink = FindPin(Filter, PINDIR_INPUT);
    ok(Sink != NULL, "%s: there is no input pin\n", Name);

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
    EnumThreadWindows(GetCurrentThreadId(), FindVideoWindow, (LPARAM)&Window);
    if (hr != S_OK || !Window)
    {
        skip("%s: ReceiveConnection returned 0x%08lx, window %p\n", Name, hr, Window);
    }
    else
    {
        TestMoves(Name, "no owner", VideoWindow, Window);
        ok(IVideoWindow_put_Owner(VideoWindow, (OAHWND)Parent) == S_OK, "%s: put_Owner failed\n", Name);
        TestMoves(Name, "owner", VideoWindow, Window);
        ok(IVideoWindow_put_Owner(VideoWindow, (OAHWND)MirroredParent) == S_OK, "%s: put_Owner failed\n", Name);
        TestMoves(Name, "mirrored owner", VideoWindow, Window);
        ok(IVideoWindow_put_Owner(VideoWindow, 0) == S_OK, "%s: put_Owner failed\n", Name);
        TestMoves(Name, "owner removed", VideoWindow, Window);
        ok(IVideoWindow_put_Owner(VideoWindow, (OAHWND)Parent) == S_OK, "%s: put_Owner failed\n", Name);
        TestMovesWithoutChildStyle(Name, "owner and WS_POPUP", VideoWindow, Window, Parent, WS_POPUP);
        TestMovesWithoutChildStyle(Name, "owner and WS_OVERLAPPED", VideoWindow, Window, Parent, WS_OVERLAPPED);
        ok(IVideoWindow_put_Owner(VideoWindow, 0) == S_OK, "%s: put_Owner failed\n", Name);
    }
    IPin_Disconnect(Sink);
    IPin_Release(Sink);
    IVideoWindow_Release(VideoWindow);
    IBaseFilter_Release(Filter);
}

START_TEST(VideoWindowPosition)
{
    HWND Top, Parent, MirroredParent;

    CoInitialize(NULL);
    Top = CreateWindowExW(0, L"static", L"top", WS_POPUP | WS_VISIBLE, 100, 90, 800, 500, NULL, NULL, NULL, NULL);
    Parent = CreateWindowExW(0, L"static", L"parent", WS_CHILD | WS_VISIBLE, 200, 50, 500, 400, Top, NULL, NULL, NULL);
    MirroredParent = CreateWindowExW(WS_EX_LAYOUTRTL, L"static", L"mirrored", WS_CHILD | WS_VISIBLE, 200, 50, 500, 400,
                                     Top, NULL, NULL, NULL);
    ok(Top && Parent && MirroredParent, "No parent windows\n");
    TestRenderer("Video Renderer", &CLSID_VideoRenderer, Parent, MirroredParent);
    TestRenderer("VMR-7", &CLSID_VideoMixingRenderer, Parent, MirroredParent);
    TestRenderer("VMR-9", &CLSID_VideoMixingRenderer9, Parent, MirroredParent);
    DestroyWindow(Top);
    CoUninitialize();
}
