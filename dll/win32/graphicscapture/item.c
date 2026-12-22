/*
 * PROJECT:     LiberNT Graphics Capture
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GraphicsCaptureItem for a window or a monitor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "private.h"

static inline struct capture_item *
item_from_IGraphicsCaptureItem(IGraphicsCaptureItem *Iface)
{
    return CONTAINING_RECORD(Iface, struct capture_item, IGraphicsCaptureItem_iface);
}

static const IGraphicsCaptureItemVtbl item_vtbl;

struct capture_item *
capture_item_from_interface(IGraphicsCaptureItem *Iface)
{
    if (!Iface || Iface->lpVtbl != &item_vtbl)
        return NULL;
    return item_from_IGraphicsCaptureItem(Iface);
}

static HRESULT WINAPI
item_QueryInterface(IGraphicsCaptureItem *Iface, REFIID Iid, void **Out)
{
    struct capture_item *Item = item_from_IGraphicsCaptureItem(Iface);

    if (!Out)
        return E_POINTER;
    *Out = NULL;
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IInspectable) ||
        IsEqualGUID(Iid, &IID_IAgileObject) || IsEqualGUID(Iid, &IID_IGraphicsCaptureItem))
        *Out = &Item->IGraphicsCaptureItem_iface;
    else if (IsEqualGUID(Iid, &IID_IWeakReferenceSource))
        *Out = &Item->WeakSource.IWeakReferenceSource_iface;
    else
        return E_NOINTERFACE;
    IUnknown_AddRef((IUnknown *)*Out);
    return S_OK;
}

static ULONG WINAPI
item_AddRef(IGraphicsCaptureItem *Iface)
{
    struct capture_item *Item = item_from_IGraphicsCaptureItem(Iface);
    ULONG Refcount = weak_reference_strong_add_ref(&Item->WeakSource);

    assert(Refcount > 1);
    return Refcount;
}

static ULONG WINAPI
item_Release(IGraphicsCaptureItem *Iface)
{
    struct capture_item *Item = item_from_IGraphicsCaptureItem(Iface);
    ULONG Refcount = weak_reference_strong_release(&Item->WeakSource);

    assert(Refcount != ~0u);
    if (!Refcount)
    {
        event_list_clear(&Item->Closed);
        free(Item);
    }
    return Refcount;
}

static HRESULT WINAPI
item_GetIids(IGraphicsCaptureItem *Iface, ULONG *Count, IID **Iids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
item_GetRuntimeClassName(IGraphicsCaptureItem *Iface, HSTRING *Name)
{
    return inspectable_class_name(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem, Name);
}

static HRESULT WINAPI
item_GetTrustLevel(IGraphicsCaptureItem *Iface, TrustLevel *Level)
{
    if (!Level)
        return E_POINTER;
    *Level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI
item_get_DisplayName(IGraphicsCaptureItem *Iface, HSTRING *Value)
{
    struct capture_item *Item = item_from_IGraphicsCaptureItem(Iface);
    MONITORINFOEXW Info;
    WCHAR Title[256];
    int Length;

    if (!Value)
        return E_POINTER;
    *Value = NULL;
    if (Item->Window)
    {
        Length = GetWindowTextW(Item->Window, Title, ARRAYSIZE(Title));
        return WindowsCreateString(Title, Length > 0 ? Length : 0, Value);
    }
    Info.cbSize = sizeof(Info);
    if (!GetMonitorInfoW(Item->Monitor, (MONITORINFO *)&Info))
        return WindowsCreateString(L"", 0, Value);
    /* TODO: report the friendly name of the monitor */
    return WindowsCreateString(Info.szDevice, (UINT32)wcslen(Info.szDevice), Value);
}

BOOL
capture_item_get_rect(struct capture_item *Item, RECT *Rect, BOOL *Gone)
{
    MONITORINFO Info = { sizeof(Info) };

    *Gone = FALSE;
    SetRectEmpty(Rect);
    if (Item->Window)
    {
        if (!IsWindow(Item->Window))
        {
            *Gone = TRUE;
            return FALSE;
        }
        if (FAILED(DwmGetWindowAttribute(Item->Window, DWMWA_EXTENDED_FRAME_BOUNDS, Rect, sizeof(*Rect))) &&
            !GetWindowRect(Item->Window, Rect))
        {
            return FALSE;
        }
        return Rect->right > Rect->left && Rect->bottom > Rect->top;
    }
    if (!GetMonitorInfoW(Item->Monitor, &Info))
    {
        *Gone = TRUE;
        return FALSE;
    }
    *Rect = Info.rcMonitor;
    return TRUE;
}

static HRESULT WINAPI
item_get_Size(IGraphicsCaptureItem *Iface, SizeInt32 *Value)
{
    struct capture_item *Item = item_from_IGraphicsCaptureItem(Iface);
    RECT Rect;
    BOOL Gone;

    if (!Value)
        return E_POINTER;
    Value->Width = Value->Height = 0;
    if (capture_item_get_rect(Item, &Rect, &Gone))
    {
        Value->Width = Rect.right - Rect.left;
        Value->Height = Rect.bottom - Rect.top;
    }
    return S_OK;
}

static HRESULT WINAPI
item_add_Closed(IGraphicsCaptureItem *Iface, ITypedEventHandler_GraphicsCaptureItem_IInspectable *Handler,
                EventRegistrationToken *Token)
{
    return event_list_add(&item_from_IGraphicsCaptureItem(Iface)->Closed, (IUnknown *)Handler, Token);
}

static HRESULT WINAPI
item_remove_Closed(IGraphicsCaptureItem *Iface, EventRegistrationToken Token)
{
    return event_list_remove(&item_from_IGraphicsCaptureItem(Iface)->Closed, Token);
}

static const IGraphicsCaptureItemVtbl item_vtbl =
{
    item_QueryInterface,
    item_AddRef,
    item_Release,
    item_GetIids,
    item_GetRuntimeClassName,
    item_GetTrustLevel,
    item_get_DisplayName,
    item_get_Size,
    item_add_Closed,
    item_remove_Closed,
};

void
capture_item_raise_closed(struct capture_item *Item)
{
    IUnknown **Handlers;
    UINT Count, Index;

    if (InterlockedCompareExchange(&Item->ClosedRaised, TRUE, FALSE))
        return;
    Count = event_list_snapshot(&Item->Closed, &Handlers);
    for (Index = 0; Index < Count; Index++)
    {
        ITypedEventHandler_GraphicsCaptureItem_IInspectable_Invoke(
            (ITypedEventHandler_GraphicsCaptureItem_IInspectable *)Handlers[Index], &Item->IGraphicsCaptureItem_iface, NULL);
    }
    event_list_release_snapshot(Handlers, Count);
}

HRESULT
capture_item_create(HWND Window, HMONITOR Monitor, struct capture_item **Out)
{
    struct capture_item *Item;
    HRESULT Hr;

    *Out = NULL;
    if (!(Item = calloc(1, sizeof(*Item))))
        return E_OUTOFMEMORY;
    Item->IGraphicsCaptureItem_iface.lpVtbl = &item_vtbl;
    Item->Window = Window;
    Item->Monitor = Monitor;
    InitializeSRWLock(&Item->Closed.Lock);
    if (FAILED(Hr = weak_reference_source_init(&Item->WeakSource, (IUnknown *)&Item->IGraphicsCaptureItem_iface)))
    {
        free(Item);
        return Hr;
    }
    *Out = Item;
    return S_OK;
}
