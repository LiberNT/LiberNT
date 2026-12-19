/*
 * PROJECT:     LiberNT Graphics Capture
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared declarations of the Windows.Graphics.Capture runtime classes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <assert.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>

#define COBJMACROS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winstring.h>
#include <objbase.h>
#include <roapi.h>
#include <activation.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dwmapi.h>

#define WIDL_using_Windows_Foundation
#define WIDL_using_Windows_Graphics
#define WIDL_using_Windows_Graphics_Capture
#define WIDL_using_Windows_Graphics_DirectX
#define WIDL_using_Windows_Graphics_DirectX_Direct3D11
#define WIDL_using_Windows_Security_Authorization_AppCapabilityAccess
#define WIDL_using_Windows_System
#define WIDL_using_Windows_UI
#define WIDL_using_Windows_UI_Composition
#include <windows.foundation.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <wine/debug.h>
#include "weakref.h"

struct event_entry
{
    IUnknown *Handler;
    INT64 Token;
};

struct event_list
{
    SRWLOCK Lock;
    struct event_entry *Entries;
    UINT Count;
    UINT Capacity;
    INT64 NextToken;
};

HRESULT event_list_add(struct event_list *List, IUnknown *Handler, EventRegistrationToken *Token);
HRESULT event_list_remove(struct event_list *List, EventRegistrationToken Token);
UINT event_list_snapshot(struct event_list *List, IUnknown ***Handlers);
void event_list_release_snapshot(IUnknown **Handlers, UINT Count);
void event_list_clear(struct event_list *List);

struct capture_item
{
    IGraphicsCaptureItem IGraphicsCaptureItem_iface;
    struct weak_reference_source WeakSource;
    HWND Window;
    HMONITOR Monitor;
    struct event_list Closed;
    LONG ClosedRaised;
};

HRESULT capture_item_create(HWND Window, HMONITOR Monitor, struct capture_item **Item);
struct capture_item *capture_item_from_interface(IGraphicsCaptureItem *Iface);
BOOL capture_item_get_rect(struct capture_item *Item, RECT *Rect, BOOL *Gone);
void capture_item_raise_closed(struct capture_item *Item);

HRESULT frame_pool_create(IDirect3DDevice *Device, DirectXPixelFormat Format, INT32 Buffers, SizeInt32 Size,
                          BOOL FreeThreaded, IDirect3D11CaptureFramePool **Pool);

extern IActivationFactory *item_factory;
extern IActivationFactory *pool_factory;
extern IActivationFactory *session_factory;
extern IActivationFactory *access_factory;

HRESULT inspectable_class_name(const WCHAR *Name, HSTRING *Value);
