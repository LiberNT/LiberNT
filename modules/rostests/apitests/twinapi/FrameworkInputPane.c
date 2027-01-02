/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window can ask FrameworkInputPane to tell it about the touch keyboard
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <shobjidl.h>

static LONG HandlerReferences = 1;

static
HRESULT
WINAPI
Handler_QueryInterface(
    IFrameworkInputPaneHandler *iface,
    REFIID riid,
    void **ppv)
{
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IFrameworkInputPaneHandler))
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    HandlerReferences++;
    *ppv = iface;
    return S_OK;
}

static
ULONG
WINAPI
Handler_AddRef(IFrameworkInputPaneHandler *iface)
{
    return ++HandlerReferences;
}

static
ULONG
WINAPI
Handler_Release(IFrameworkInputPaneHandler *iface)
{
    return --HandlerReferences;
}

static
HRESULT
WINAPI
Handler_Showing(
    IFrameworkInputPaneHandler *iface,
    RECT *Location,
    BOOL InView)
{
    return S_OK;
}

static
HRESULT
WINAPI
Handler_Hiding(
    IFrameworkInputPaneHandler *iface,
    BOOL InView)
{
    return S_OK;
}

static const IFrameworkInputPaneHandlerVtbl Handler_Vtbl =
{
    Handler_QueryInterface,
    Handler_AddRef,
    Handler_Release,
    Handler_Showing,
    Handler_Hiding,
};

static
void
TestRefused(
    IFrameworkInputPane *Pane,
    HWND Window,
    IFrameworkInputPaneHandler *Handler,
    HRESULT Expected)
{
    DWORD Cookie = 0xdead;
    HRESULT hr = IFrameworkInputPane_AdviseWithHWND(Pane, Window, Handler, &Cookie);

    ok(hr == Expected, "Window %p, handler %p: hr 0x%08lx, expected 0x%08lx\n", Window, Handler, hr, Expected);
    ok(Cookie == 0, "Window %p, handler %p: cookie 0x%lx\n", Window, Handler, Cookie);
    ok(HandlerReferences == 1, "Window %p, handler %p: %ld references\n", Window, Handler, HandlerReferences);
}

START_TEST(FrameworkInputPane)
{
    IFrameworkInputPaneHandler Handler = { &Handler_Vtbl };
    IFrameworkInputPane *Pane = NULL;
    DWORD First = 0, Second = 0;
    RECT Location = { 1, 2, 3, 4 };
    HWND Window;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx: hr 0x%08lx\n", hr);
    hr = CoCreateInstance(&CLSID_FrameworkInputPane, NULL, CLSCTX_INPROC_SERVER, &IID_IFrameworkInputPane, (void **)&Pane);
    ok(hr == S_OK, "CoCreateInstance: hr 0x%08lx\n", hr);
    if (FAILED(hr))
    {
        skip("No FrameworkInputPane\n");
        CoUninitialize();
        return;
    }

    hr = IFrameworkInputPane_Location(Pane, &Location);
    ok(hr == S_OK, "Location: hr 0x%08lx\n", hr);
    ok(IsRectEmpty(&Location), "Location: %s\n", wine_dbgstr_rect(&Location));
    hr = IFrameworkInputPane_Location(Pane, NULL);
    ok(hr == E_INVALIDARG, "Location without a rectangle: hr 0x%08lx\n", hr);

    Window = CreateWindowExW(0, L"STATIC", NULL, WS_POPUP, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    hr = IFrameworkInputPane_AdviseWithHWND(Pane, Window, &Handler, &First);
    ok(hr == S_OK, "First: hr 0x%08lx\n", hr);
    hr = IFrameworkInputPane_AdviseWithHWND(Pane, Window, &Handler, &Second);
    ok(hr == S_OK, "Second: hr 0x%08lx\n", hr);
    ok(First && Second && First != Second, "Cookies %lu and %lu\n", First, Second);
    ok(HandlerReferences == 3, "%ld references\n", HandlerReferences);

    hr = IFrameworkInputPane_Unadvise(Pane, First);
    ok(hr == S_OK, "Unadvise: hr 0x%08lx\n", hr);
    ok(HandlerReferences == 2, "%ld references\n", HandlerReferences);
    hr = IFrameworkInputPane_Unadvise(Pane, First);
    ok(hr == TYPE_E_ELEMENTNOTFOUND, "Unadvise again: hr 0x%08lx\n", hr);
    hr = IFrameworkInputPane_Unadvise(Pane, 0);
    ok(hr == TYPE_E_ELEMENTNOTFOUND, "Unadvise 0: hr 0x%08lx\n", hr);
    hr = IFrameworkInputPane_Unadvise(Pane, Second);
    ok(hr == S_OK, "Unadvise: hr 0x%08lx\n", hr);
    ok(HandlerReferences == 1, "%ld references\n", HandlerReferences);

    TestRefused(Pane, NULL, &Handler, E_INVALIDARG);
    TestRefused(Pane, Window, NULL, E_INVALIDARG);
    TestRefused(Pane, (HWND)(ULONG_PTR)0x7ffe, &Handler, HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE));
    TestRefused(Pane, GetDesktopWindow(), &Handler, E_ACCESSDENIED);
    hr = IFrameworkInputPane_AdviseWithHWND(Pane, Window, &Handler, NULL);
    ok(hr == E_INVALIDARG, "No cookie: hr 0x%08lx\n", hr);

    hr = IFrameworkInputPane_AdviseWithHWND(Pane, Window, &Handler, &First);
    ok(hr == S_OK, "Last: hr 0x%08lx\n", hr);
    ok(IFrameworkInputPane_Release(Pane) == 0, "The object is still alive\n");
    ok(HandlerReferences == 1, "%ld references\n", HandlerReferences);

    DestroyWindow(Window);
    CoUninitialize();
}
