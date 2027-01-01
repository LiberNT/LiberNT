/*
 * PROJECT:     LiberNT twinapi.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     VirtualDesktopManager for a shell that has one desktop
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

typedef struct _DESKTOP_MANAGER
{
    IVirtualDesktopManager IVirtualDesktopManager_iface;
    LONG References;
} DESKTOP_MANAGER, *PDESKTOP_MANAGER;

static
inline
PDESKTOP_MANAGER
impl_from_IVirtualDesktopManager(IVirtualDesktopManager *iface)
{
    return CONTAINING_RECORD(iface, DESKTOP_MANAGER, IVirtualDesktopManager_iface);
}

static
HRESULT
WINAPI
DesktopManager_QueryInterface(
    IVirtualDesktopManager *iface,
    REFIID riid,
    void **ppv)
{
    if (!IsEqualIID(riid, &IID_IUnknown) &&
        !IsEqualIID(riid, &IID_IAgileObject) &&
        !IsEqualIID(riid, &IID_IVirtualDesktopManager))
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    *ppv = iface;
    IVirtualDesktopManager_AddRef(iface);
    return S_OK;
}

static
ULONG
WINAPI
DesktopManager_AddRef(IVirtualDesktopManager *iface)
{
    return InterlockedIncrement(&impl_from_IVirtualDesktopManager(iface)->References);
}

static
ULONG
WINAPI
DesktopManager_Release(IVirtualDesktopManager *iface)
{
    PDESKTOP_MANAGER This = impl_from_IVirtualDesktopManager(iface);
    LONG References = InterlockedDecrement(&This->References);

    if (!References)
    {
        HeapFree(GetProcessHeap(), 0, This);
        InterlockedDecrement(&g_ObjectCount);
    }
    return References;
}

static
HRESULT
WINAPI
DesktopManager_IsWindowOnCurrentVirtualDesktop(
    IVirtualDesktopManager *iface,
    HWND Window,
    BOOL *OnCurrentDesktop)
{
    *OnCurrentDesktop = TRUE;
    return Window ? S_OK : E_INVALIDARG;
}

static
HRESULT
WINAPI
DesktopManager_GetWindowDesktopId(
    IVirtualDesktopManager *iface,
    HWND Window,
    GUID *DesktopId)
{
    /* TODO: there are no virtual desktops, so no window is tracked */
    *DesktopId = GUID_NULL;
    return Window ? TYPE_E_ELEMENTNOTFOUND : E_INVALIDARG;
}

static
HRESULT
WINAPI
DesktopManager_MoveWindowToDesktop(
    IVirtualDesktopManager *iface,
    HWND Window,
    REFGUID DesktopId)
{
    return Window ? TYPE_E_ELEMENTNOTFOUND : E_INVALIDARG;
}

static const IVirtualDesktopManagerVtbl DesktopManager_Vtbl =
{
    DesktopManager_QueryInterface,
    DesktopManager_AddRef,
    DesktopManager_Release,
    DesktopManager_IsWindowOnCurrentVirtualDesktop,
    DesktopManager_GetWindowDesktopId,
    DesktopManager_MoveWindowToDesktop,
};

HRESULT
VirtualDesktopManager_Create(IUnknown **Object)
{
    PDESKTOP_MANAGER This = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*This));

    if (!This)
        return E_OUTOFMEMORY;

    This->IVirtualDesktopManager_iface.lpVtbl = &DesktopManager_Vtbl;
    This->References = 1;
    InterlockedIncrement(&g_ObjectCount);
    *Object = (IUnknown *)&This->IVirtualDesktopManager_iface;
    return S_OK;
}
