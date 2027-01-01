/*
 * PROJECT:     LiberNT twinapi.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FrameworkInputPane, which tells a window when the touch keyboard covers part of it
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

typedef struct _ADVISE
{
    struct _ADVISE *Next;
    IFrameworkInputPaneHandler *Handler;
    DWORD Cookie;
} ADVISE, *PADVISE;

typedef struct _INPUT_PANE
{
    IFrameworkInputPane IFrameworkInputPane_iface;
    LONG References;
    DWORD LastCookie;
    PADVISE Advises;
} INPUT_PANE, *PINPUT_PANE;

static
inline
PINPUT_PANE
impl_from_IFrameworkInputPane(IFrameworkInputPane *iface)
{
    return CONTAINING_RECORD(iface, INPUT_PANE, IFrameworkInputPane_iface);
}

static
HRESULT
WINAPI
InputPane_QueryInterface(
    IFrameworkInputPane *iface,
    REFIID riid,
    void **ppv)
{
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IFrameworkInputPane))
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    *ppv = iface;
    IFrameworkInputPane_AddRef(iface);
    return S_OK;
}

static
ULONG
WINAPI
InputPane_AddRef(IFrameworkInputPane *iface)
{
    return InterlockedIncrement(&impl_from_IFrameworkInputPane(iface)->References);
}

static
ULONG
WINAPI
InputPane_Release(IFrameworkInputPane *iface)
{
    PINPUT_PANE This = impl_from_IFrameworkInputPane(iface);
    LONG References = InterlockedDecrement(&This->References);
    PADVISE Advise;

    if (References)
        return References;

    while ((Advise = This->Advises))
    {
        This->Advises = Advise->Next;
        IFrameworkInputPaneHandler_Release(Advise->Handler);
        HeapFree(GetProcessHeap(), 0, Advise);
    }
    HeapFree(GetProcessHeap(), 0, This);
    InterlockedDecrement(&g_ObjectCount);
    return 0;
}

static
HRESULT
WINAPI
InputPane_Advise(
    IFrameworkInputPane *iface,
    IUnknown *Window,
    IFrameworkInputPaneHandler *Handler,
    DWORD *Cookie)
{
    if (!Cookie)
        return E_INVALIDARG;
    *Cookie = 0;
    if (!Window || !Handler)
        return E_INVALIDARG;

    /* TODO: CoreWindow cannot tell its HWND yet */
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
InputPane_AdviseWithHWND(
    IFrameworkInputPane *iface,
    HWND Window,
    IFrameworkInputPaneHandler *Handler,
    DWORD *Cookie)
{
    PINPUT_PANE This = impl_from_IFrameworkInputPane(iface);
    DWORD ProcessId;
    PADVISE Advise;

    if (!Cookie)
        return E_INVALIDARG;
    *Cookie = 0;
    if (!Window || !Handler)
        return E_INVALIDARG;
    if (!GetWindowThreadProcessId(Window, &ProcessId))
        return HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE);
    if (ProcessId != GetCurrentProcessId())
        return E_ACCESSDENIED;

    Advise = HeapAlloc(GetProcessHeap(), 0, sizeof(*Advise));
    if (!Advise)
        return E_OUTOFMEMORY;

    /* TODO: nothing calls the handler, as there is no touch keyboard */
    IFrameworkInputPaneHandler_AddRef(Handler);
    Advise->Handler = Handler;
    Advise->Cookie = ++This->LastCookie;
    Advise->Next = This->Advises;
    This->Advises = Advise;
    *Cookie = Advise->Cookie;
    return S_OK;
}

static
HRESULT
WINAPI
InputPane_Unadvise(
    IFrameworkInputPane *iface,
    DWORD Cookie)
{
    PADVISE *Link, Advise;

    for (Link = &impl_from_IFrameworkInputPane(iface)->Advises; (Advise = *Link); Link = &Advise->Next)
    {
        if (Advise->Cookie != Cookie)
            continue;

        *Link = Advise->Next;
        IFrameworkInputPaneHandler_Release(Advise->Handler);
        HeapFree(GetProcessHeap(), 0, Advise);
        return S_OK;
    }
    return TYPE_E_ELEMENTNOTFOUND;
}

static
HRESULT
WINAPI
InputPane_Location(
    IFrameworkInputPane *iface,
    RECT *Location)
{
    if (!Location)
        return E_INVALIDARG;

    SetRectEmpty(Location);
    return S_OK;
}

static const IFrameworkInputPaneVtbl InputPane_Vtbl =
{
    InputPane_QueryInterface,
    InputPane_AddRef,
    InputPane_Release,
    InputPane_Advise,
    InputPane_AdviseWithHWND,
    InputPane_Unadvise,
    InputPane_Location,
};

HRESULT
FrameworkInputPane_Create(IUnknown **Object)
{
    PINPUT_PANE This = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*This));

    if (!This)
        return E_OUTOFMEMORY;

    This->IFrameworkInputPane_iface.lpVtbl = &InputPane_Vtbl;
    This->References = 1;
    InterlockedIncrement(&g_ObjectCount);
    *Object = (IUnknown *)&This->IFrameworkInputPane_iface;
    return S_OK;
}
