/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     VirtualDesktopManager and a window that the shell does not track
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <shobjidl.h>

static
void
TestWindow(
    IVirtualDesktopManager *Manager,
    HWND Window,
    const char *Name,
    HRESULT Current,
    HRESULT Id)
{
    BOOL OnCurrent = 77;
    GUID Desktop = IID_IUnknown;
    HRESULT hr;

    hr = IVirtualDesktopManager_IsWindowOnCurrentVirtualDesktop(Manager, Window, &OnCurrent);
    ok(hr == Current, "%s: hr 0x%08lx, expected 0x%08lx\n", Name, hr, Current);
    ok(OnCurrent == TRUE, "%s: current %d\n", Name, OnCurrent);

    hr = IVirtualDesktopManager_GetWindowDesktopId(Manager, Window, &Desktop);
    ok(hr == Id, "%s: hr 0x%08lx, expected 0x%08lx\n", Name, hr, Id);
    ok(IsEqualGUID(&Desktop, &GUID_NULL), "%s: desktop %s\n", Name, wine_dbgstr_guid(&Desktop));
}

START_TEST(VirtualDesktopManager)
{
    IVirtualDesktopManager *Manager = NULL;
    HWND Window;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx: hr 0x%08lx\n", hr);
    hr = CoCreateInstance(&CLSID_VirtualDesktopManager, NULL, CLSCTX_INPROC_SERVER, &IID_IVirtualDesktopManager, (void **)&Manager);
    ok(hr == S_OK, "CoCreateInstance: hr 0x%08lx\n", hr);
    if (FAILED(hr))
    {
        skip("No VirtualDesktopManager\n");
        CoUninitialize();
        return;
    }

    /* The Windows shell does not track a window that was never shown */
    Window = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", NULL, WS_POPUP, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    TestWindow(Manager, Window, "hidden", S_OK, TYPE_E_ELEMENTNOTFOUND);
    TestWindow(Manager, (HWND)(ULONG_PTR)0x7ffe, "no such window", S_OK, TYPE_E_ELEMENTNOTFOUND);
    TestWindow(Manager, NULL, "NULL", E_INVALIDARG, E_INVALIDARG);

    hr = IVirtualDesktopManager_MoveWindowToDesktop(Manager, Window, &IID_IUnknown);
    ok(hr == TYPE_E_ELEMENTNOTFOUND, "Move to an unknown desktop: hr 0x%08lx\n", hr);
    hr = IVirtualDesktopManager_MoveWindowToDesktop(Manager, NULL, &IID_IUnknown);
    ok(hr == E_INVALIDARG, "Move NULL: hr 0x%08lx\n", hr);

    DestroyWindow(Window);
    IVirtualDesktopManager_Release(Manager);
    CoUninitialize();
}
