/*
 * PROJECT:     LiberNT PDF runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PDF renderer native interop object
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <initguid.h>
#include <windows.data.pdf.interop.h>

typedef struct _PDF_RENDERER
{
    IPdfRendererNative IPdfRendererNative_iface;
    LONG RefCount;
    IDXGIDevice *Device;
} PDF_RENDERER;

static PDF_RENDERER *
ImplFromIPdfRendererNative(
    _In_ IPdfRendererNative *Iface)
{
    return CONTAINING_RECORD(Iface, PDF_RENDERER, IPdfRendererNative_iface);
}

static HRESULT STDMETHODCALLTYPE
PdfRenderer_QueryInterface(
    _In_ IPdfRendererNative *Iface,
    _In_ REFIID Riid,
    _Out_ void **Object)
{
    if (Object == NULL)
        return E_POINTER;

    if (IsEqualIID(Riid, &IID_IUnknown) || IsEqualIID(Riid, &IID_IPdfRendererNative))
    {
        *Object = Iface;
        IPdfRendererNative_AddRef(Iface);
        return S_OK;
    }

    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE
PdfRenderer_AddRef(
    _In_ IPdfRendererNative *Iface)
{
    PDF_RENDERER *Renderer = ImplFromIPdfRendererNative(Iface);
    LONG RefCount = InterlockedIncrement(&Renderer->RefCount);

    assert(RefCount > 1);
    return RefCount;
}

static ULONG STDMETHODCALLTYPE
PdfRenderer_Release(
    _In_ IPdfRendererNative *Iface)
{
    PDF_RENDERER *Renderer = ImplFromIPdfRendererNative(Iface);
    LONG RefCount = InterlockedDecrement(&Renderer->RefCount);

    assert(RefCount >= 0);
    if (RefCount == 0)
    {
        IDXGIDevice_Release(Renderer->Device);
        HeapFree(GetProcessHeap(), 0, Renderer);
    }
    return RefCount;
}

static HRESULT STDMETHODCALLTYPE
PdfRenderer_RenderPageToSurface(
    _In_ IPdfRendererNative *Iface,
    _In_ IUnknown *PdfPage,
    _In_ IDXGISurface *Surface,
    _In_ POINT Offset,
    _In_opt_ PDF_RENDER_PARAMS *RenderParams)
{
    /* TODO: no Windows.Data.Pdf.PdfPage runtime class exists to render; every page is refused */
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE
PdfRenderer_RenderPageToDeviceContext(
    _In_ IPdfRendererNative *Iface,
    _In_ IUnknown *PdfPage,
    _In_ ID2D1DeviceContext *DeviceContext,
    _In_opt_ PDF_RENDER_PARAMS *RenderParams)
{
    /* TODO: no Windows.Data.Pdf.PdfPage runtime class exists to render; every page is refused */
    return E_NOTIMPL;
}

static const IPdfRendererNativeVtbl PdfRendererVtbl =
{
    PdfRenderer_QueryInterface,
    PdfRenderer_AddRef,
    PdfRenderer_Release,
    PdfRenderer_RenderPageToSurface,
    PdfRenderer_RenderPageToDeviceContext,
};

HRESULT
WINAPI
PdfCreateRenderer(
    _In_ IDXGIDevice *Device,
    _Out_ IPdfRendererNative **Renderer)
{
    PDF_RENDERER *Object;

    *Renderer = NULL;
    if (Device == NULL)
        return E_INVALIDARG;

    Object = HeapAlloc(GetProcessHeap(), 0, sizeof(*Object));
    if (Object == NULL)
        return E_OUTOFMEMORY;

    Object->IPdfRendererNative_iface.lpVtbl = &PdfRendererVtbl;
    Object->RefCount = 1;
    Object->Device = Device;
    IDXGIDevice_AddRef(Device);

    *Renderer = &Object->IPdfRendererNative_iface;
    return S_OK;
}
