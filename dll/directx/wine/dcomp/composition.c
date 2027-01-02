/*
 * PROJECT:     LiberNT DirectComposition
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows.UI.Composition classes on top of DirectComposition
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winuser.h"
#include "initguid.h"
#include "objidl.h"
#include "winstring.h"
#include "roapi.h"
#include "activation.h"
#include "dxgi.h"
#include "d3d11.h"
#include "wine/debug.h"
#include "wine/list.h"

#include "dcomp_private.h"
#include "expression.h"
#include "libernt/dcompsurface.h"
#include "libernt/ntdcomp.h"

#define WIDL_using_Windows_Foundation
#define WIDL_using_Windows_Foundation_Numerics
#define WIDL_using_Windows_Graphics_DirectX
#define WIDL_using_Windows_System
#define WIDL_using_Windows_UI
#define WIDL_using_Windows_UI_Core
#define WIDL_using_Windows_UI_Input
#define WIDL_using_Windows_UI_Composition
#define WIDL_using_Windows_UI_Composition_Core
#define WIDL_using_Windows_UI_Composition_Desktop
#define WIDL_using_Windows_UI_Composition_Interactions
#include "windows.foundation.h"
#include "windows.foundation.numerics.h"
#include "windows.ui.composition.h"
#include "windows.ui.composition.core.h"
#include "windows.ui.composition.desktop.h"
#include "windows.ui.composition.interactions.h"
#include "windows.ui.composition.interop.h"

WINE_DEFAULT_DEBUG_CHANNEL(dcomp);

HRESULT WINAPI DCompositionCreateDevice3(IUnknown *rendering_device, REFIID iid, void **device);

static const GUID IID_IDCompositionDesktopDevice_local =
    {0x5f4633fe, 0x1e08, 0x4cb8, {0x8c, 0x75, 0xce, 0x24, 0x33, 0x3f, 0x56, 0x02}};

struct compositor;
struct object;

enum property_flags
{
    PROPERTY_FRAME_BY_FRAME = 1,
    PROPERTY_MISSING = 2,
};

struct property
{
    const WCHAR *name;
    enum value_type type;
    SIZE_T offset;
    UINT flags;
    void *data;
};

struct class_info
{
    const WCHAR *name;
    void *(*query)(struct object *object, REFIID iid);
    void (*destroy)(struct object *object);
    BOOL not_closable;
    const struct property *properties;
    void (*abandon)(struct object *object);
};

struct object
{
    ICompositionObject ICompositionObject_iface;
    IClosable IClosable_iface;
    const struct class_info *class;
    struct object *outer;
    LONG ref;
    LONG holds;
    struct compositor *compositor;
    struct list runs;
    struct list bindings;
    struct list shadows;
    struct property_set *properties;
};

static void object_free_properties(struct object *object);
static HRESULT object_get_properties(struct object *object, ICompositionPropertySet **value);
static void object_disconnect(struct object *object, const void *field, SIZE_T size);
static void object_read(struct object *object, const void *field, void *value, SIZE_T size);
static void object_free_shadows(struct object *object);
static void object_abandon(struct object *object);
static HRESULT object_start_animation(struct object *object, HSTRING name, ICompositionAnimation *animation);
static HRESULT object_stop_animation(struct object *object, HSTRING name);

static HRESULT object_QueryInterface(struct object *object, REFIID iid, void **out)
{
    void *iface;

    TRACE("object %p, iid %s, out %p.\n", object, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    if (!(iface = object->class->query(object, iid)))
    {
        if (IsEqualGUID(iid, &IID_ICompositionObject))
            iface = object->compositor ? &object->ICompositionObject_iface : NULL;
        else if (IsEqualGUID(iid, &IID_IClosable))
            iface = object->class->not_closable ? NULL : &object->IClosable_iface;
        else if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IInspectable) || IsEqualGUID(iid, &IID_IAgileObject))
            iface = object->class->query(object, NULL);
    }
    *out = iface;
    if (!iface)
    {
        FIXME("%s does not implement %s.\n", debugstr_w(object->class->name), debugstr_guid(iid));
        return E_NOINTERFACE;
    }
    IUnknown_AddRef((IUnknown *)iface);
    return S_OK;
}

static void compositor_release(struct compositor *compositor);

static ULONG object_AddRef(struct object *object)
{
    if (object->outer)
        return object_AddRef(object->outer);
    return InterlockedIncrement(&object->ref);
}

/* Expressions hold an object without a visible reference: one that the program gave up keeps its values for them. */
static void object_hold(struct object *object)
{
    if (object->outer)
        object = object->outer;
    InterlockedIncrement(&object->holds);
}

static void object_drop(struct object *object)
{
    struct compositor *compositor;

    if (object->outer)
        object = object->outer;
    if (InterlockedDecrement(&object->holds))
        return;
    compositor = object->compositor;
    object_free_properties(object);
    object_free_shadows(object);
    object->class->destroy(object);
    free(object);
    if (compositor)
        compositor_release(compositor);
}

static ULONG object_Release(struct object *object)
{
    ULONG ref;

    if (object->outer)
        return object_Release(object->outer);
    ref = InterlockedDecrement(&object->ref);
    if (!ref)
    {
        if (object->compositor)
            object_abandon(object);
        object_drop(object);
    }
    return ref;
}

static HRESULT object_GetIids(struct object *object, ULONG *count, IID **iids)
{
    FIXME("object %p, count %p, iids %p stub!\n", object, count, iids);
    return E_NOTIMPL;
}

static HRESULT object_GetRuntimeClassName(struct object *object, HSTRING *name)
{
    if (!name)
        return E_POINTER;
    return WindowsCreateString(object->class->name, wcslen(object->class->name), name);
}

static HRESULT object_GetTrustLevel(struct object *object, TrustLevel *level)
{
    if (!level)
        return E_POINTER;
    *level = BaseTrust;
    return S_OK;
}

#define DEFINE_IUNKNOWN(pfx, iface_type, impl_type) \
    static inline impl_type *impl_from_##iface_type(iface_type *iface) \
    { return CONTAINING_RECORD(iface, impl_type, iface_type##_iface); } \
    static HRESULT WINAPI pfx##_QueryInterface(iface_type *iface, REFIID iid, void **out) \
    { return object_QueryInterface((struct object *)impl_from_##iface_type(iface), iid, out); } \
    static ULONG WINAPI pfx##_AddRef(iface_type *iface) \
    { return object_AddRef((struct object *)impl_from_##iface_type(iface)); } \
    static ULONG WINAPI pfx##_Release(iface_type *iface) \
    { return object_Release((struct object *)impl_from_##iface_type(iface)); }

#define DEFINE_IINSPECTABLE(pfx, iface_type, impl_type) \
    static inline impl_type *impl_from_##iface_type(iface_type *iface) \
    { return CONTAINING_RECORD(iface, impl_type, iface_type##_iface); } \
    static HRESULT WINAPI pfx##_QueryInterface(iface_type *iface, REFIID iid, void **out) \
    { return object_QueryInterface((struct object *)impl_from_##iface_type(iface), iid, out); } \
    static ULONG WINAPI pfx##_AddRef(iface_type *iface) \
    { return object_AddRef((struct object *)impl_from_##iface_type(iface)); } \
    static ULONG WINAPI pfx##_Release(iface_type *iface) \
    { return object_Release((struct object *)impl_from_##iface_type(iface)); } \
    static HRESULT WINAPI pfx##_GetIids(iface_type *iface, ULONG *count, IID **iids) \
    { return object_GetIids((struct object *)impl_from_##iface_type(iface), count, iids); } \
    static HRESULT WINAPI pfx##_GetRuntimeClassName(iface_type *iface, HSTRING *name) \
    { return object_GetRuntimeClassName((struct object *)impl_from_##iface_type(iface), name); } \
    static HRESULT WINAPI pfx##_GetTrustLevel(iface_type *iface, TrustLevel *level) \
    { return object_GetTrustLevel((struct object *)impl_from_##iface_type(iface), level); }

#define IUNKNOWN_ENTRIES(pfx) pfx##_QueryInterface, pfx##_AddRef, pfx##_Release
#define IINSPECTABLE_ENTRIES(pfx) IUNKNOWN_ENTRIES(pfx), pfx##_GetIids, pfx##_GetRuntimeClassName, pfx##_GetTrustLevel

#define DEFINE_GET(pfx, iface_type, name, type, expr) \
    static HRESULT WINAPI pfx##_get_##name(iface_type *iface, type *value) \
    { \
        if (!value) \
            return E_POINTER; \
        *value = impl_from_##iface_type(iface)->expr; \
        return S_OK; \
    }

#define DEFINE_PROPERTY(pfx, iface_type, name, type, expr, owner) \
    static HRESULT WINAPI pfx##_get_##name(iface_type *iface, type *value) \
    { \
        if (!value) \
            return E_POINTER; \
        object_read(&impl_from_##iface_type(iface)->object, &impl_from_##iface_type(iface)->expr, value, sizeof(*value)); \
        return S_OK; \
    } \
    static HRESULT WINAPI pfx##_put_##name(iface_type *iface, type value) \
    { \
        struct compositor *compositor = impl_from_##iface_type(iface)->owner; \
        compositor_lock(compositor); \
        object_disconnect(&impl_from_##iface_type(iface)->object, &impl_from_##iface_type(iface)->expr, sizeof(value)); \
        impl_from_##iface_type(iface)->expr = value; \
        compositor_unlock_changed(compositor); \
        return S_OK; \
    }

#define DEFINE_FIXED_PROPERTY(pfx, iface_type, name, type, initial, is_initial) \
    static HRESULT WINAPI pfx##_get_##name(iface_type *iface, type *value) \
    { \
        type fixed = initial; \
        if (!value) \
            return E_POINTER; \
        *value = fixed; \
        return S_OK; \
    } \
    static HRESULT WINAPI pfx##_put_##name(iface_type *iface, type value) \
    { \
        if (is_initial) \
            return S_OK; \
        FIXME("iface %p, " #name " stub!\n", iface); \
        return E_NOTIMPL; \
    }

struct controller
{
    struct object object;
    ICompositorController ICompositorController_iface;
    struct compositor *compositor;
    struct list handlers;
    LONG64 next_token;
};

struct compositor
{
    struct object object;
    ICompositor ICompositor_iface;
    ICompositor2 ICompositor2_iface;
    ICompositor6 ICompositor6_iface;
    ICompositorWithBlurredWallpaperBackdropBrush ICompositorWithBlurredWallpaperBackdropBrush_iface;
    ICompositorInterop ICompositorInterop_iface;
    ICompositorDesktopInterop ICompositorDesktopInterop_iface;
    CRITICAL_SECTION cs;
    IDCompositionDesktopDevice *device;
    ID3D11Device *color_device;
    UINT color_generation;
    struct controller *controller;
    struct list targets;
    struct list runs;
    struct list batches;
    struct list bindings;
    struct list driven;
    struct list garbage;
    IDispatcherQueue *queue;
    UINT64 next_serial;
    UINT64 pass;
    BOOL pending;
    BOOL commits_itself;
    BOOL animated;
    BOOL ticking;
};

struct commit_handler
{
    struct list entry;
    ITypedEventHandler_CompositorController_IInspectable *handler;
    LONG64 token;
};

static void compositor_release(struct compositor *compositor)
{
    ICompositor_Release(&compositor->ICompositor_iface);
}

static void compositor_lock(struct compositor *compositor)
{
    EnterCriticalSection(&compositor->cs);
}

static void bindings_free(struct list *bindings);

static void compositor_unlock(struct compositor *compositor)
{
    struct list garbage = LIST_INIT(garbage);

    if (compositor->cs.RecursionCount == 1)
        list_move_tail(&garbage, &compositor->garbage);
    LeaveCriticalSection(&compositor->cs);
    bindings_free(&garbage);
}

static void compositor_unlock_changed(struct compositor *compositor);
static HRESULT compositor_commit(struct compositor *compositor);

static inline struct object *impl_from_ICompositionObject(ICompositionObject *iface)
{
    return CONTAINING_RECORD(iface, struct object, ICompositionObject_iface);
}

static inline struct object *impl_from_IClosable(IClosable *iface)
{
    return CONTAINING_RECORD(iface, struct object, IClosable_iface);
}

#define DEFINE_OBJECT_METHODS(pfx, iface_type) \
    static HRESULT WINAPI pfx##_QueryInterface(iface_type *iface, REFIID iid, void **out) \
    { return object_QueryInterface(impl_from_##iface_type(iface), iid, out); } \
    static ULONG WINAPI pfx##_AddRef(iface_type *iface) \
    { return object_AddRef(impl_from_##iface_type(iface)); } \
    static ULONG WINAPI pfx##_Release(iface_type *iface) \
    { return object_Release(impl_from_##iface_type(iface)); } \
    static HRESULT WINAPI pfx##_GetIids(iface_type *iface, ULONG *count, IID **iids) \
    { return object_GetIids(impl_from_##iface_type(iface), count, iids); } \
    static HRESULT WINAPI pfx##_GetRuntimeClassName(iface_type *iface, HSTRING *name) \
    { return object_GetRuntimeClassName(impl_from_##iface_type(iface), name); } \
    static HRESULT WINAPI pfx##_GetTrustLevel(iface_type *iface, TrustLevel *level) \
    { return object_GetTrustLevel(impl_from_##iface_type(iface), level); }

DEFINE_OBJECT_METHODS(composition_object, ICompositionObject)
DEFINE_OBJECT_METHODS(closable, IClosable)

static HRESULT WINAPI composition_object_get_Compositor(ICompositionObject *iface, ICompositor **value)
{
    if (!value)
        return E_POINTER;
    *value = &impl_from_ICompositionObject(iface)->compositor->ICompositor_iface;
    ICompositor_AddRef(*value);
    return S_OK;
}

static HRESULT WINAPI composition_object_get_Dispatcher(ICompositionObject *iface, ICoreDispatcher **value)
{
    FIXME("iface %p, value %p stub!\n", iface, value);
    return E_NOTIMPL;
}

static HRESULT WINAPI composition_object_get_Properties(ICompositionObject *iface, ICompositionPropertySet **value)
{
    TRACE("iface %p, value %p.\n", iface, value);
    return object_get_properties(impl_from_ICompositionObject(iface), value);
}

static HRESULT WINAPI composition_object_StartAnimation(ICompositionObject *iface, HSTRING name, ICompositionAnimation *animation)
{
    return object_start_animation(impl_from_ICompositionObject(iface), name, animation);
}

static HRESULT WINAPI composition_object_StopAnimation(ICompositionObject *iface, HSTRING name)
{
    return object_stop_animation(impl_from_ICompositionObject(iface), name);
}

static const ICompositionObjectVtbl composition_object_vtbl =
{
    IINSPECTABLE_ENTRIES(composition_object),
    composition_object_get_Compositor,
    composition_object_get_Dispatcher,
    composition_object_get_Properties,
    composition_object_StartAnimation,
    composition_object_StopAnimation,
};

/* TODO: release the resources before the last reference goes away */
static HRESULT WINAPI closable_Close(IClosable *iface)
{
    TRACE("iface %p.\n", iface);
    return S_OK;
}

static const IClosableVtbl closable_vtbl =
{
    IINSPECTABLE_ENTRIES(closable),
    closable_Close,
};

static void object_init(struct object *object, const struct class_info *class, struct compositor *compositor)
{
    object->ICompositionObject_iface.lpVtbl = &composition_object_vtbl;
    object->IClosable_iface.lpVtbl = &closable_vtbl;
    object->class = class;
    object->ref = 1;
    object->holds = 1;
    object->compositor = compositor;
    list_init(&object->runs);
    list_init(&object->bindings);
    list_init(&object->shadows);
    if (compositor)
        ICompositor_AddRef(&compositor->ICompositor_iface);
}

/* An object inside another one lives and dies with it. */
static void object_init_inner(struct object *object, const struct class_info *class, struct object *outer)
{
    object_init(object, class, NULL);
    object->compositor = outer->compositor;
    object->outer = outer;
}

static struct object *object_get_root(struct object *object)
{
    while (object->outer)
        object = object->outer;
    return object;
}

static void object_destroy_nothing(struct object *object)
{
}

/* ==================== Surfaces ==================== */

struct graphics_device
{
    struct object object;
    ICompositionGraphicsDevice ICompositionGraphicsDevice_iface;
    ICompositionGraphicsDeviceInterop ICompositionGraphicsDeviceInterop_iface;
    IUnknown *rendering_device;
    IDCompositionSurfaceFactory *factory;
};

struct surface
{
    struct object object;
    ICompositionSurface ICompositionSurface_iface;
    ICompositionDrawingSurface ICompositionDrawingSurface_iface;
    ICompositionDrawingSurfaceInterop ICompositionDrawingSurfaceInterop_iface;
    struct graphics_device *device;
    IDCompositionSurface *surface;
    SIZE size;
    DirectXPixelFormat format;
    DirectXAlphaMode alpha_mode;
};

DEFINE_IINSPECTABLE(surface, ICompositionSurface, struct surface)

static const ICompositionSurfaceVtbl surface_vtbl = { IINSPECTABLE_ENTRIES(surface) };

DEFINE_IINSPECTABLE(drawing_surface, ICompositionDrawingSurface, struct surface)
DEFINE_GET(drawing_surface, ICompositionDrawingSurface, AlphaMode, DirectXAlphaMode, alpha_mode)
DEFINE_GET(drawing_surface, ICompositionDrawingSurface, PixelFormat, DirectXPixelFormat, format)

static HRESULT WINAPI drawing_surface_get_Size(ICompositionDrawingSurface *iface, Size *value)
{
    struct surface *surface = impl_from_ICompositionDrawingSurface(iface);

    if (!value)
        return E_POINTER;
    compositor_lock(surface->object.compositor);
    value->Width = surface->size.cx;
    value->Height = surface->size.cy;
    compositor_unlock(surface->object.compositor);
    return S_OK;
}

static const ICompositionDrawingSurfaceVtbl drawing_surface_vtbl =
{
    IINSPECTABLE_ENTRIES(drawing_surface),
    drawing_surface_get_AlphaMode,
    drawing_surface_get_PixelFormat,
    drawing_surface_get_Size,
};

DEFINE_IUNKNOWN(surface_interop, ICompositionDrawingSurfaceInterop, struct surface)

static HRESULT surface_resize(struct surface *surface, SIZE size)
{
    ILiberNTCompositionSurface *resizable;
    HRESULT hr = S_OK;

    if (size.cx < 0 || size.cy < 0)
        return E_INVALIDARG;
    if (!size.cx || !size.cy)
    {
        if (surface->surface)
            IUnknown_Release((IUnknown *)surface->surface);
        surface->surface = NULL;
    }
    else if (!surface->surface)
    {
        hr = surface->device->factory->lpVtbl->CreateSurface(surface->device->factory, size.cx, size.cy,
                (DXGI_FORMAT)surface->format, (DXGI_ALPHA_MODE)surface->alpha_mode, &surface->surface);
    }
    else if (SUCCEEDED(hr = IUnknown_QueryInterface((IUnknown *)surface->surface, &IID_ILiberNTCompositionSurface, (void **)&resizable)))
    {
        hr = resizable->lpVtbl->Resize(resizable, size.cx, size.cy);
        resizable->lpVtbl->Release(resizable);
    }
    if (SUCCEEDED(hr))
        surface->size = size;
    return hr;
}

static HRESULT WINAPI surface_interop_BeginDraw(ICompositionDrawingSurfaceInterop *iface, const RECT *rect, REFIID iid,
        void **object, POINT *offset)
{
    struct surface *surface = impl_from_ICompositionDrawingSurfaceInterop(iface);
    HRESULT hr = E_INVALIDARG;

    TRACE("iface %p, rect %s, iid %s, object %p, offset %p.\n", iface, wine_dbgstr_rect(rect), debugstr_guid(iid), object, offset);

    compositor_lock(surface->object.compositor);
    if (surface->surface)
        hr = surface->surface->lpVtbl->BeginDraw(surface->surface, rect, iid, object, offset);
    compositor_unlock(surface->object.compositor);
    return hr;
}

static HRESULT WINAPI surface_interop_EndDraw(ICompositionDrawingSurfaceInterop *iface)
{
    struct surface *surface = impl_from_ICompositionDrawingSurfaceInterop(iface);
    HRESULT hr = E_INVALIDARG;

    TRACE("iface %p.\n", iface);

    compositor_lock(surface->object.compositor);
    if (surface->surface)
        hr = surface->surface->lpVtbl->EndDraw(surface->surface);
    compositor_unlock_changed(surface->object.compositor);
    return hr;
}

static HRESULT WINAPI surface_interop_Resize(ICompositionDrawingSurfaceInterop *iface, SIZE size)
{
    struct surface *surface = impl_from_ICompositionDrawingSurfaceInterop(iface);
    HRESULT hr;

    TRACE("iface %p, size %ldx%ld.\n", iface, size.cx, size.cy);

    compositor_lock(surface->object.compositor);
    hr = surface_resize(surface, size);
    compositor_unlock_changed(surface->object.compositor);
    return hr;
}

static HRESULT WINAPI surface_interop_Scroll(ICompositionDrawingSurfaceInterop *iface, const RECT *scroll, const RECT *clip,
        int x, int y)
{
    struct surface *surface = impl_from_ICompositionDrawingSurfaceInterop(iface);
    HRESULT hr = E_INVALIDARG;

    TRACE("iface %p, scroll %s, clip %s, x %d, y %d.\n", iface, wine_dbgstr_rect(scroll), wine_dbgstr_rect(clip), x, y);

    compositor_lock(surface->object.compositor);
    if (surface->surface)
        hr = surface->surface->lpVtbl->Scroll(surface->surface, scroll, clip, x, y);
    compositor_unlock_changed(surface->object.compositor);
    return hr;
}

static HRESULT WINAPI surface_interop_ResumeDraw(ICompositionDrawingSurfaceInterop *iface)
{
    struct surface *surface = impl_from_ICompositionDrawingSurfaceInterop(iface);
    HRESULT hr = E_INVALIDARG;

    compositor_lock(surface->object.compositor);
    if (surface->surface)
        hr = surface->surface->lpVtbl->ResumeDraw(surface->surface);
    compositor_unlock(surface->object.compositor);
    return hr;
}

static HRESULT WINAPI surface_interop_SuspendDraw(ICompositionDrawingSurfaceInterop *iface)
{
    struct surface *surface = impl_from_ICompositionDrawingSurfaceInterop(iface);
    HRESULT hr = E_INVALIDARG;

    compositor_lock(surface->object.compositor);
    if (surface->surface)
        hr = surface->surface->lpVtbl->SuspendDraw(surface->surface);
    compositor_unlock(surface->object.compositor);
    return hr;
}

static const ICompositionDrawingSurfaceInteropVtbl surface_interop_vtbl =
{
    IUNKNOWN_ENTRIES(surface_interop),
    surface_interop_BeginDraw,
    surface_interop_EndDraw,
    surface_interop_Resize,
    surface_interop_Scroll,
    surface_interop_ResumeDraw,
    surface_interop_SuspendDraw,
};

static void *surface_query(struct object *object, REFIID iid)
{
    struct surface *surface = (struct surface *)object;

    if (!iid || IsEqualGUID(iid, &IID_ICompositionDrawingSurface))
        return &surface->ICompositionDrawingSurface_iface;
    if (IsEqualGUID(iid, &IID_ICompositionSurface))
        return &surface->ICompositionSurface_iface;
    if (IsEqualGUID(iid, &IID_ICompositionDrawingSurfaceInterop))
        return &surface->ICompositionDrawingSurfaceInterop_iface;
    return NULL;
}

static void surface_destroy(struct object *object)
{
    struct surface *surface = (struct surface *)object;

    if (surface->surface)
        IUnknown_Release((IUnknown *)surface->surface);
    object_Release(&surface->device->object);
}

static const struct class_info surface_class = { RuntimeClass_Windows_UI_Composition_CompositionDrawingSurface, surface_query, surface_destroy };

DEFINE_IINSPECTABLE(graphics_device, ICompositionGraphicsDevice, struct graphics_device)

static HRESULT WINAPI graphics_device_CreateDrawingSurface(ICompositionGraphicsDevice *iface, Size pixels, DirectXPixelFormat format,
        DirectXAlphaMode mode, ICompositionDrawingSurface **result)
{
    struct graphics_device *device = impl_from_ICompositionGraphicsDevice(iface);
    struct surface *surface;
    SIZE size = { pixels.Width, pixels.Height };
    HRESULT hr;

    TRACE("iface %p, size %.8ex%.8e, format %d, mode %d, result %p.\n", iface, pixels.Width, pixels.Height, format, mode, result);

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (!(surface = calloc(1, sizeof(*surface))))
        return E_OUTOFMEMORY;
    object_init(&surface->object, &surface_class, device->object.compositor);
    surface->ICompositionSurface_iface.lpVtbl = &surface_vtbl;
    surface->ICompositionDrawingSurface_iface.lpVtbl = &drawing_surface_vtbl;
    surface->ICompositionDrawingSurfaceInterop_iface.lpVtbl = &surface_interop_vtbl;
    surface->device = device;
    object_AddRef(&device->object);
    surface->format = format;
    surface->alpha_mode = mode;

    compositor_lock(device->object.compositor);
    hr = surface_resize(surface, size);
    compositor_unlock(device->object.compositor);
    if (FAILED(hr))
    {
        object_Release(&surface->object);
        return hr;
    }
    *result = &surface->ICompositionDrawingSurface_iface;
    return S_OK;
}

/* TODO: report a replaced rendering device */
static HRESULT WINAPI graphics_device_add_RenderingDeviceReplaced(ICompositionGraphicsDevice *iface,
        ITypedEventHandler_CompositionGraphicsDevice_RenderingDeviceReplacedEventArgs *handler, EventRegistrationToken *token)
{
    FIXME("iface %p, handler %p, token %p semi-stub!\n", iface, handler, token);
    if (!handler || !token)
        return E_POINTER;
    token->value = 1;
    return S_OK;
}

static HRESULT WINAPI graphics_device_remove_RenderingDeviceReplaced(ICompositionGraphicsDevice *iface, EventRegistrationToken token)
{
    TRACE("iface %p, token %#I64x.\n", iface, token.value);
    return S_OK;
}

static const ICompositionGraphicsDeviceVtbl graphics_device_vtbl =
{
    IINSPECTABLE_ENTRIES(graphics_device),
    graphics_device_CreateDrawingSurface,
    graphics_device_add_RenderingDeviceReplaced,
    graphics_device_remove_RenderingDeviceReplaced,
};

DEFINE_IUNKNOWN(graphics_device_interop, ICompositionGraphicsDeviceInterop, struct graphics_device)

static HRESULT WINAPI graphics_device_interop_GetRenderingDevice(ICompositionGraphicsDeviceInterop *iface, IUnknown **value)
{
    if (!value)
        return E_POINTER;
    *value = impl_from_ICompositionGraphicsDeviceInterop(iface)->rendering_device;
    IUnknown_AddRef(*value);
    return S_OK;
}

static HRESULT WINAPI graphics_device_interop_SetRenderingDevice(ICompositionGraphicsDeviceInterop *iface, IUnknown *value)
{
    FIXME("iface %p, value %p stub!\n", iface, value);
    return E_NOTIMPL;
}

static const ICompositionGraphicsDeviceInteropVtbl graphics_device_interop_vtbl =
{
    IUNKNOWN_ENTRIES(graphics_device_interop),
    graphics_device_interop_GetRenderingDevice,
    graphics_device_interop_SetRenderingDevice,
};

static void *graphics_device_query(struct object *object, REFIID iid)
{
    struct graphics_device *device = (struct graphics_device *)object;

    if (!iid || IsEqualGUID(iid, &IID_ICompositionGraphicsDevice))
        return &device->ICompositionGraphicsDevice_iface;
    if (IsEqualGUID(iid, &IID_ICompositionGraphicsDeviceInterop))
        return &device->ICompositionGraphicsDeviceInterop_iface;
    return NULL;
}

static void graphics_device_destroy(struct object *object)
{
    struct graphics_device *device = (struct graphics_device *)object;

    if (device->factory)
        IUnknown_Release((IUnknown *)device->factory);
    IUnknown_Release(device->rendering_device);
}

static const struct class_info graphics_device_class =
    { RuntimeClass_Windows_UI_Composition_CompositionGraphicsDevice, graphics_device_query, graphics_device_destroy };

/* ==================== Brushes ==================== */

enum brush_type
{
    BRUSH_COLOR,
    BRUSH_SURFACE,
    BRUSH_NINE_GRID,
};

struct insets
{
    FLOAT left, top, right, bottom;
};

struct brush
{
    struct object object;
    ICompositionBrush ICompositionBrush_iface;
    ICompositionColorBrush ICompositionColorBrush_iface;
    ICompositionSurfaceBrush ICompositionSurfaceBrush_iface;
    ICompositionSurfaceBrush3 ICompositionSurfaceBrush3_iface;
    ICompositionNineGridBrush ICompositionNineGridBrush_iface;
    enum brush_type type;

    Color color;
    BOOL color_drawn;
    UINT color_generation;
    IDCompositionSurface *color_surface;

    ICompositionSurface *surface;
    CompositionStretch stretch;
    FLOAT horizontal_ratio;
    FLOAT vertical_ratio;
    boolean snap_to_pixels;

    struct brush *source;
    struct insets insets;
    struct insets scales;
    boolean center_hollow;
};

DEFINE_IINSPECTABLE(brush, ICompositionBrush, struct brush)

static const ICompositionBrushVtbl brush_vtbl = { IINSPECTABLE_ENTRIES(brush) };

DEFINE_IINSPECTABLE(color_brush, ICompositionColorBrush, struct brush)

static HRESULT WINAPI color_brush_get_Color(ICompositionColorBrush *iface, Color *value)
{
    struct brush *brush = impl_from_ICompositionColorBrush(iface);

    if (!value)
        return E_POINTER;
    object_read(&brush->object, &brush->color, value, sizeof(*value));
    return S_OK;
}

static HRESULT WINAPI color_brush_put_Color(ICompositionColorBrush *iface, Color value)
{
    struct brush *brush = impl_from_ICompositionColorBrush(iface);

    compositor_lock(brush->object.compositor);
    object_disconnect(&brush->object, &brush->color, sizeof(brush->color));
    brush->color = value;
    brush->color_drawn = FALSE;
    compositor_unlock_changed(brush->object.compositor);
    return S_OK;
}

static const ICompositionColorBrushVtbl color_brush_vtbl =
{
    IINSPECTABLE_ENTRIES(color_brush),
    color_brush_get_Color,
    color_brush_put_Color,
};

DEFINE_IINSPECTABLE(surface_brush, ICompositionSurfaceBrush, struct brush)
DEFINE_FIXED_PROPERTY(surface_brush, ICompositionSurfaceBrush, BitmapInterpolationMode, CompositionBitmapInterpolationMode,
        CompositionBitmapInterpolationMode_Linear, value == CompositionBitmapInterpolationMode_Linear)
DEFINE_PROPERTY(surface_brush, ICompositionSurfaceBrush, HorizontalAlignmentRatio, FLOAT, horizontal_ratio, object.compositor)
DEFINE_PROPERTY(surface_brush, ICompositionSurfaceBrush, Stretch, CompositionStretch, stretch, object.compositor)
DEFINE_PROPERTY(surface_brush, ICompositionSurfaceBrush, VerticalAlignmentRatio, FLOAT, vertical_ratio, object.compositor)

static HRESULT WINAPI surface_brush_get_Surface(ICompositionSurfaceBrush *iface, ICompositionSurface **value)
{
    struct brush *brush = impl_from_ICompositionSurfaceBrush(iface);

    if (!value)
        return E_POINTER;
    compositor_lock(brush->object.compositor);
    if ((*value = brush->surface))
        ICompositionSurface_AddRef(*value);
    compositor_unlock(brush->object.compositor);
    return S_OK;
}

static HRESULT WINAPI surface_brush_put_Surface(ICompositionSurfaceBrush *iface, ICompositionSurface *value)
{
    struct brush *brush = impl_from_ICompositionSurfaceBrush(iface);
    ICompositionSurface *previous;

    TRACE("iface %p, value %p.\n", iface, value);

    if (value && (value->lpVtbl != &surface_vtbl || impl_from_ICompositionSurface(value)->object.compositor != brush->object.compositor))
        return E_INVALIDARG;
    if (value)
        ICompositionSurface_AddRef(value);
    compositor_lock(brush->object.compositor);
    previous = brush->surface;
    brush->surface = value;
    compositor_unlock_changed(brush->object.compositor);
    if (previous)
        ICompositionSurface_Release(previous);
    return S_OK;
}

static const ICompositionSurfaceBrushVtbl surface_brush_vtbl =
{
    IINSPECTABLE_ENTRIES(surface_brush),
    surface_brush_get_BitmapInterpolationMode,
    surface_brush_put_BitmapInterpolationMode,
    surface_brush_get_HorizontalAlignmentRatio,
    surface_brush_put_HorizontalAlignmentRatio,
    surface_brush_get_Stretch,
    surface_brush_put_Stretch,
    surface_brush_get_Surface,
    surface_brush_put_Surface,
    surface_brush_get_VerticalAlignmentRatio,
    surface_brush_put_VerticalAlignmentRatio,
};

/* TODO: align the surface with the pixels of the target */
DEFINE_IINSPECTABLE(surface_brush3, ICompositionSurfaceBrush3, struct brush)
DEFINE_PROPERTY(surface_brush3, ICompositionSurfaceBrush3, SnapToPixels, boolean, snap_to_pixels, object.compositor)

static const ICompositionSurfaceBrush3Vtbl surface_brush3_vtbl =
{
    IINSPECTABLE_ENTRIES(surface_brush3),
    surface_brush3_get_SnapToPixels,
    surface_brush3_put_SnapToPixels,
};

DEFINE_IINSPECTABLE(nine_grid, ICompositionNineGridBrush, struct brush)
DEFINE_PROPERTY(nine_grid, ICompositionNineGridBrush, BottomInset, FLOAT, insets.bottom, object.compositor)
DEFINE_PROPERTY(nine_grid, ICompositionNineGridBrush, BottomInsetScale, FLOAT, scales.bottom, object.compositor)
DEFINE_PROPERTY(nine_grid, ICompositionNineGridBrush, IsCenterHollow, boolean, center_hollow, object.compositor)
DEFINE_PROPERTY(nine_grid, ICompositionNineGridBrush, LeftInset, FLOAT, insets.left, object.compositor)
DEFINE_PROPERTY(nine_grid, ICompositionNineGridBrush, LeftInsetScale, FLOAT, scales.left, object.compositor)
DEFINE_PROPERTY(nine_grid, ICompositionNineGridBrush, RightInset, FLOAT, insets.right, object.compositor)
DEFINE_PROPERTY(nine_grid, ICompositionNineGridBrush, RightInsetScale, FLOAT, scales.right, object.compositor)
DEFINE_PROPERTY(nine_grid, ICompositionNineGridBrush, TopInset, FLOAT, insets.top, object.compositor)
DEFINE_PROPERTY(nine_grid, ICompositionNineGridBrush, TopInsetScale, FLOAT, scales.top, object.compositor)

static HRESULT get_brush(struct compositor *compositor, struct brush **member, ICompositionBrush **value)
{
    if (!value)
        return E_POINTER;
    compositor_lock(compositor);
    if ((*value = *member ? &(*member)->ICompositionBrush_iface : NULL))
        ICompositionBrush_AddRef(*value);
    compositor_unlock(compositor);
    return S_OK;
}

static HRESULT put_brush(struct compositor *compositor, struct brush **member, ICompositionBrush *value, BOOL allow_nine_grid)
{
    struct brush *brush = NULL, *previous;

    if (value)
    {
        if (value->lpVtbl != &brush_vtbl)
            return E_INVALIDARG;
        brush = impl_from_ICompositionBrush(value);
        if (brush->object.compositor != compositor || (brush->type == BRUSH_NINE_GRID && !allow_nine_grid))
            return E_INVALIDARG;
        object_AddRef(&brush->object);
    }
    compositor_lock(compositor);
    previous = *member;
    *member = brush;
    compositor_unlock_changed(compositor);
    if (previous)
        object_Release(&previous->object);
    return S_OK;
}

static HRESULT WINAPI nine_grid_get_Source(ICompositionNineGridBrush *iface, ICompositionBrush **value)
{
    struct brush *brush = impl_from_ICompositionNineGridBrush(iface);
    return get_brush(brush->object.compositor, &brush->source, value);
}

static HRESULT WINAPI nine_grid_put_Source(ICompositionNineGridBrush *iface, ICompositionBrush *value)
{
    struct brush *brush = impl_from_ICompositionNineGridBrush(iface);
    TRACE("iface %p, value %p.\n", iface, value);
    return put_brush(brush->object.compositor, &brush->source, value, FALSE);
}

static HRESULT nine_grid_set(struct brush *brush, struct insets *member, FLOAT left, FLOAT top, FLOAT right, FLOAT bottom)
{
    compositor_lock(brush->object.compositor);
    member->left = left;
    member->top = top;
    member->right = right;
    member->bottom = bottom;
    compositor_unlock_changed(brush->object.compositor);
    return S_OK;
}

static HRESULT WINAPI nine_grid_SetInsets(ICompositionNineGridBrush *iface, FLOAT inset)
{
    struct brush *brush = impl_from_ICompositionNineGridBrush(iface);
    return nine_grid_set(brush, &brush->insets, inset, inset, inset, inset);
}

static HRESULT WINAPI nine_grid_SetInsetsWithValues(ICompositionNineGridBrush *iface, FLOAT left, FLOAT top, FLOAT right, FLOAT bottom)
{
    struct brush *brush = impl_from_ICompositionNineGridBrush(iface);
    return nine_grid_set(brush, &brush->insets, left, top, right, bottom);
}

static HRESULT WINAPI nine_grid_SetInsetScales(ICompositionNineGridBrush *iface, FLOAT scale)
{
    struct brush *brush = impl_from_ICompositionNineGridBrush(iface);
    return nine_grid_set(brush, &brush->scales, scale, scale, scale, scale);
}

static HRESULT WINAPI nine_grid_SetInsetScalesWithValues(ICompositionNineGridBrush *iface, FLOAT left, FLOAT top, FLOAT right, FLOAT bottom)
{
    struct brush *brush = impl_from_ICompositionNineGridBrush(iface);
    return nine_grid_set(brush, &brush->scales, left, top, right, bottom);
}

static const ICompositionNineGridBrushVtbl nine_grid_vtbl =
{
    IINSPECTABLE_ENTRIES(nine_grid),
    nine_grid_get_BottomInset,
    nine_grid_put_BottomInset,
    nine_grid_get_BottomInsetScale,
    nine_grid_put_BottomInsetScale,
    nine_grid_get_IsCenterHollow,
    nine_grid_put_IsCenterHollow,
    nine_grid_get_LeftInset,
    nine_grid_put_LeftInset,
    nine_grid_get_LeftInsetScale,
    nine_grid_put_LeftInsetScale,
    nine_grid_get_RightInset,
    nine_grid_put_RightInset,
    nine_grid_get_RightInsetScale,
    nine_grid_put_RightInsetScale,
    nine_grid_get_Source,
    nine_grid_put_Source,
    nine_grid_get_TopInset,
    nine_grid_put_TopInset,
    nine_grid_get_TopInsetScale,
    nine_grid_put_TopInsetScale,
    nine_grid_SetInsets,
    nine_grid_SetInsetsWithValues,
    nine_grid_SetInsetScales,
    nine_grid_SetInsetScalesWithValues,
};

static void *brush_query(struct object *object, REFIID iid)
{
    struct brush *brush = (struct brush *)object;

    if (iid && IsEqualGUID(iid, &IID_ICompositionBrush))
        return &brush->ICompositionBrush_iface;
    if (brush->type == BRUSH_COLOR && (!iid || IsEqualGUID(iid, &IID_ICompositionColorBrush)))
        return &brush->ICompositionColorBrush_iface;
    if (brush->type == BRUSH_SURFACE && (!iid || IsEqualGUID(iid, &IID_ICompositionSurfaceBrush)))
        return &brush->ICompositionSurfaceBrush_iface;
    if (brush->type == BRUSH_SURFACE && IsEqualGUID(iid, &IID_ICompositionSurfaceBrush3))
        return &brush->ICompositionSurfaceBrush3_iface;
    if (brush->type == BRUSH_NINE_GRID && (!iid || IsEqualGUID(iid, &IID_ICompositionNineGridBrush)))
        return &brush->ICompositionNineGridBrush_iface;
    return NULL;
}

static void brush_abandon(struct object *object)
{
    struct brush *brush = (struct brush *)object, *source = brush->source;

    brush->source = NULL;
    if (source)
        object_Release(&source->object);
}

static void brush_destroy(struct object *object)
{
    struct brush *brush = (struct brush *)object;

    if (brush->color_surface)
        IUnknown_Release((IUnknown *)brush->color_surface);
    if (brush->surface)
        ICompositionSurface_Release(brush->surface);
}

static const struct property color_brush_properties[] =
{
    { L"Color", VALUE_COLOR, offsetof(struct brush, color), PROPERTY_FRAME_BY_FRAME },
    { NULL }
};

static const struct property surface_brush_properties[] =
{
    { L"HorizontalAlignmentRatio", VALUE_SCALAR, offsetof(struct brush, horizontal_ratio), PROPERTY_FRAME_BY_FRAME },
    { L"VerticalAlignmentRatio", VALUE_SCALAR, offsetof(struct brush, vertical_ratio), PROPERTY_FRAME_BY_FRAME },
    { NULL }
};

static const struct class_info brush_classes[] =
{
    [BRUSH_COLOR] = { RuntimeClass_Windows_UI_Composition_CompositionColorBrush, brush_query, brush_destroy, FALSE, color_brush_properties },
    [BRUSH_SURFACE] = { RuntimeClass_Windows_UI_Composition_CompositionSurfaceBrush, brush_query, brush_destroy, FALSE, surface_brush_properties },
    [BRUSH_NINE_GRID] = { RuntimeClass_Windows_UI_Composition_CompositionNineGridBrush, brush_query, brush_destroy, FALSE, NULL, brush_abandon },
};

static struct brush *brush_create(struct compositor *compositor, enum brush_type type)
{
    struct brush *brush;

    if (!(brush = calloc(1, sizeof(*brush))))
        return NULL;
    object_init(&brush->object, &brush_classes[type], compositor);
    brush->ICompositionBrush_iface.lpVtbl = &brush_vtbl;
    brush->ICompositionColorBrush_iface.lpVtbl = &color_brush_vtbl;
    brush->ICompositionSurfaceBrush_iface.lpVtbl = &surface_brush_vtbl;
    brush->ICompositionSurfaceBrush3_iface.lpVtbl = &surface_brush3_vtbl;
    brush->ICompositionNineGridBrush_iface.lpVtbl = &nine_grid_vtbl;
    brush->type = type;
    brush->stretch = CompositionStretch_Uniform;
    brush->horizontal_ratio = 0.5f;
    brush->vertical_ratio = 0.5f;
    brush->scales.left = brush->scales.top = brush->scales.right = brush->scales.bottom = 1.0f;
    return brush;
}

static HRESULT brush_draw_color(struct brush *brush)
{
    static const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
    struct compositor *compositor = brush->object.compositor;
    IDCompositionSurfaceFactory *factory;
    ID3D11DeviceContext *context;
    ID3D11Texture2D *texture;
    D3D11_BOX box = { 0, 0, 0, 0, 0, 1 };
    DWORD pixel;
    POINT offset;
    HRESULT hr;

    if (brush->color_generation != compositor->color_generation)
    {
        brush->color_generation = compositor->color_generation;
        brush->color_drawn = FALSE;
        if (brush->color_surface)
            IUnknown_Release((IUnknown *)brush->color_surface);
        brush->color_surface = NULL;
    }
    if (brush->color_drawn)
        return S_OK;
    if (!compositor->color_device && FAILED(hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, ARRAY_SIZE(levels), D3D11_SDK_VERSION, &compositor->color_device, NULL, NULL)))
        return hr;
    if (!brush->color_surface)
    {
        if (FAILED(hr = compositor->device->lpVtbl->CreateSurfaceFactory(compositor->device, (IUnknown *)compositor->color_device,
                (IUnknown **)&factory)))
            return hr;
        hr = factory->lpVtbl->CreateSurface(factory, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, &brush->color_surface);
        IUnknown_Release((IUnknown *)factory);
        if (FAILED(hr))
            return hr;
    }
    if (FAILED(hr = brush->color_surface->lpVtbl->BeginDraw(brush->color_surface, NULL, &IID_ID3D11Texture2D, (void **)&texture, &offset)))
        return hr;
    pixel = brush->color.A << 24 | brush->color.R * brush->color.A / 255 << 16 | brush->color.G * brush->color.A / 255 << 8 |
            brush->color.B * brush->color.A / 255;
    box.left = offset.x;
    box.top = offset.y;
    box.right = offset.x + 1;
    box.bottom = offset.y + 1;
    ID3D11Device_GetImmediateContext(compositor->color_device, &context);
    ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource *)texture, 0, &box, &pixel, sizeof(pixel), 0);
    ID3D11DeviceContext_Release(context);
    ID3D11Texture2D_Release(texture);
    hr = brush->color_surface->lpVtbl->EndDraw(brush->color_surface);
    brush->color_drawn = SUCCEEDED(hr);
    return hr;
}

/* ==================== Easing functions ==================== */

enum ease_type
{
    EASE_LINEAR,
    EASE_BEZIER,
    EASE_STEPS,
    EASE_HOLD,
};

struct ease
{
    enum ease_type type;
    Vector2 points[2];
    INT32 steps;
    INT32 first_step;
    INT32 last_step;
    boolean first_single;
    boolean last_single;
};

struct easing
{
    struct object object;
    ICompositionEasingFunction ICompositionEasingFunction_iface;
    ILinearEasingFunction ILinearEasingFunction_iface;
    ICubicBezierEasingFunction ICubicBezierEasingFunction_iface;
    IStepEasingFunction IStepEasingFunction_iface;
    struct ease ease;
};

DEFINE_IINSPECTABLE(easing, ICompositionEasingFunction, struct easing)
DEFINE_IINSPECTABLE(linear, ILinearEasingFunction, struct easing)
DEFINE_IINSPECTABLE(bezier, ICubicBezierEasingFunction, struct easing)
DEFINE_GET(bezier, ICubicBezierEasingFunction, ControlPoint1, Vector2, ease.points[0])
DEFINE_GET(bezier, ICubicBezierEasingFunction, ControlPoint2, Vector2, ease.points[1])

static const ICompositionEasingFunctionVtbl easing_vtbl = { IINSPECTABLE_ENTRIES(easing) };
static const ILinearEasingFunctionVtbl linear_vtbl = { IINSPECTABLE_ENTRIES(linear) };
static const ICubicBezierEasingFunctionVtbl bezier_vtbl =
{
    IINSPECTABLE_ENTRIES(bezier),
    bezier_get_ControlPoint1,
    bezier_get_ControlPoint2,
};

DEFINE_IINSPECTABLE(steps, IStepEasingFunction, struct easing)
DEFINE_PROPERTY(steps, IStepEasingFunction, FinalStep, INT32, ease.last_step, object.compositor)
DEFINE_PROPERTY(steps, IStepEasingFunction, InitialStep, INT32, ease.first_step, object.compositor)
DEFINE_PROPERTY(steps, IStepEasingFunction, IsFinalStepSingleFrame, boolean, ease.last_single, object.compositor)
DEFINE_PROPERTY(steps, IStepEasingFunction, IsInitialStepSingleFrame, boolean, ease.first_single, object.compositor)
DEFINE_GET(steps, IStepEasingFunction, StepCount, INT32, ease.steps)

static HRESULT WINAPI steps_put_StepCount(IStepEasingFunction *iface, INT32 value)
{
    struct easing *easing = impl_from_IStepEasingFunction(iface);

    TRACE("iface %p, value %d.\n", iface, value);

    if (value <= 0)
        return E_INVALIDARG;
    compositor_lock(easing->object.compositor);
    if (easing->ease.last_step == easing->ease.steps)
        easing->ease.last_step = value;
    easing->ease.steps = value;
    compositor_unlock(easing->object.compositor);
    return S_OK;
}

static const IStepEasingFunctionVtbl steps_vtbl =
{
    IINSPECTABLE_ENTRIES(steps),
    steps_get_FinalStep,
    steps_put_FinalStep,
    steps_get_InitialStep,
    steps_put_InitialStep,
    steps_get_IsFinalStepSingleFrame,
    steps_put_IsFinalStepSingleFrame,
    steps_get_IsInitialStepSingleFrame,
    steps_put_IsInitialStepSingleFrame,
    steps_get_StepCount,
    steps_put_StepCount,
};

static void *easing_query(struct object *object, REFIID iid)
{
    struct easing *easing = (struct easing *)object;

    if (!iid || IsEqualGUID(iid, &IID_ICompositionEasingFunction))
        return &easing->ICompositionEasingFunction_iface;
    if (easing->ease.type == EASE_LINEAR && IsEqualGUID(iid, &IID_ILinearEasingFunction))
        return &easing->ILinearEasingFunction_iface;
    if (easing->ease.type == EASE_BEZIER && IsEqualGUID(iid, &IID_ICubicBezierEasingFunction))
        return &easing->ICubicBezierEasingFunction_iface;
    if (easing->ease.type == EASE_STEPS && IsEqualGUID(iid, &IID_IStepEasingFunction))
        return &easing->IStepEasingFunction_iface;
    return NULL;
}

static const struct class_info easing_classes[] =
{
    [EASE_LINEAR] = { RuntimeClass_Windows_UI_Composition_LinearEasingFunction, easing_query, object_destroy_nothing },
    [EASE_BEZIER] = { RuntimeClass_Windows_UI_Composition_CubicBezierEasingFunction, easing_query, object_destroy_nothing },
    [EASE_STEPS] = { RuntimeClass_Windows_UI_Composition_StepEasingFunction, easing_query, object_destroy_nothing },
};

static struct easing *easing_create(struct compositor *compositor, enum ease_type type)
{
    struct easing *easing;

    if (!(easing = calloc(1, sizeof(*easing))))
        return NULL;
    object_init(&easing->object, &easing_classes[type], compositor);
    easing->ICompositionEasingFunction_iface.lpVtbl = &easing_vtbl;
    easing->ILinearEasingFunction_iface.lpVtbl = &linear_vtbl;
    easing->ICubicBezierEasingFunction_iface.lpVtbl = &bezier_vtbl;
    easing->IStepEasingFunction_iface.lpVtbl = &steps_vtbl;
    easing->ease.type = type;
    return easing;
}

/* ==================== Animations ==================== */

struct parameter
{
    struct list entry;
    struct object *object;
    struct value value;
    UINT length;
    WCHAR name[1];
};

struct key
{
    FLOAT progress;
    FLOAT value[4];
    struct ease ease;
    struct expression *expression;
};

struct animation
{
    struct object object;
    ICompositionAnimation ICompositionAnimation_iface;
    ICompositionAnimation2 ICompositionAnimation2_iface;
    ICompositionAnimationBase ICompositionAnimationBase_iface;
    IExpressionAnimation IExpressionAnimation_iface;
    IKeyFrameAnimation IKeyFrameAnimation_iface;
    IScalarKeyFrameAnimation IScalarKeyFrameAnimation_iface;
    IVector2KeyFrameAnimation IVector2KeyFrameAnimation_iface;
    IVector3KeyFrameAnimation IVector3KeyFrameAnimation_iface;
    IVector4KeyFrameAnimation IVector4KeyFrameAnimation_iface;
    IQuaternionKeyFrameAnimation IQuaternionKeyFrameAnimation_iface;
    IColorKeyFrameAnimation IColorKeyFrameAnimation_iface;
    IBooleanKeyFrameAnimation IBooleanKeyFrameAnimation_iface;
    enum value_type type;
    BOOL is_expression;
    HSTRING expression;
    HSTRING target;
    struct list parameters;
    struct key *keys;
    INT32 key_count;
    TimeSpan delay;
    TimeSpan duration;
    AnimationIterationBehavior iteration;
    INT32 iteration_count;
    AnimationStopBehavior stop;
    CompositionColorSpace color_space;
};

static struct parameter *parameters_find(const struct list *parameters, const WCHAR *name, UINT length)
{
    struct parameter *parameter;

    LIST_FOR_EACH_ENTRY(parameter, parameters, struct parameter, entry)
        if (parameter->length == length && !_wcsnicmp(parameter->name, name, length))
            return parameter;
    return NULL;
}

static void parameter_free(struct parameter *parameter)
{
    if (parameter->object)
        object_drop(parameter->object);
    free(parameter);
}

static void parameters_free(struct list *parameters)
{
    struct parameter *parameter, *next;

    LIST_FOR_EACH_ENTRY_SAFE(parameter, next, parameters, struct parameter, entry)
    {
        list_remove(&parameter->entry);
        parameter_free(parameter);
    }
}

static BOOL parameters_copy(struct list *to, const struct list *from)
{
    struct parameter *parameter, *copy;

    LIST_FOR_EACH_ENTRY(parameter, from, struct parameter, entry)
    {
        const SIZE_T size = FIELD_OFFSET(struct parameter, name[parameter->length]);

        if (!(copy = malloc(size)))
            return FALSE;
        memcpy(copy, parameter, size);
        if (copy->object)
            object_hold(copy->object);
        list_add_tail(to, &copy->entry);
    }
    return TRUE;
}

static HRESULT animation_set_parameter(struct animation *animation, HSTRING key, const struct value *value, struct object *object)
{
    struct compositor *compositor = animation->object.compositor;
    struct parameter *parameter, *previous;
    const WCHAR *name;
    UINT32 length;

    name = WindowsGetStringRawBuffer(key, &length);
    if (!length)
        return E_INVALIDARG;
    if (!(parameter = calloc(1, FIELD_OFFSET(struct parameter, name[length]))))
        return E_OUTOFMEMORY;
    memcpy(parameter->name, name, length * sizeof(*name));
    parameter->length = length;
    if (value)
        parameter->value = *value;
    if ((parameter->object = object))
        object_hold(object);

    compositor_lock(compositor);
    if ((previous = parameters_find(&animation->parameters, name, length)))
        list_remove(&previous->entry);
    list_add_tail(&animation->parameters, &parameter->entry);
    compositor_unlock(compositor);
    if (previous)
        parameter_free(previous);
    return S_OK;
}

static HRESULT animation_insert(struct animation *animation, FLOAT progress, const FLOAT *value, struct expression *expression,
        ICompositionEasingFunction *function)
{
    struct compositor *compositor = animation->object.compositor;
    struct key key, *keys;
    INT32 i;

    TRACE("animation %p, progress %.8e, function %p.\n", animation, progress, function);

    if (!(progress >= 0.0f && progress <= 1.0f) || (function && function->lpVtbl != &easing_vtbl))
        return E_INVALIDARG;
    memset(&key, 0, sizeof(key));
    key.progress = progress;
    if (value)
        memcpy(key.value, value, value_components[animation->type] * sizeof(*value));
    key.expression = expression;

    compositor_lock(compositor);
    if (function)
        key.ease = impl_from_ICompositionEasingFunction(function)->ease;
    if (animation->type == VALUE_BOOLEAN)
        key.ease.type = EASE_HOLD;
    for (i = 0; i < animation->key_count && animation->keys[i].progress < progress; ++i)
        ;
    if (i == animation->key_count || animation->keys[i].progress != progress)
    {
        if (!(keys = realloc(animation->keys, (animation->key_count + 1) * sizeof(*keys))))
        {
            compositor_unlock(compositor);
            return E_OUTOFMEMORY;
        }
        memmove(&keys[i + 1], &keys[i], (animation->key_count - i) * sizeof(*keys));
        animation->keys = keys;
        ++animation->key_count;
    }
    else
        expression_release(animation->keys[i].expression);
    animation->keys[i] = key;
    compositor_unlock(compositor);
    return S_OK;
}

DEFINE_IINSPECTABLE(animation, ICompositionAnimation, struct animation)

static HRESULT WINAPI animation_ClearAllParameters(ICompositionAnimation *iface)
{
    struct animation *animation = impl_from_ICompositionAnimation(iface);
    struct list parameters = LIST_INIT(parameters);

    TRACE("iface %p.\n", iface);

    compositor_lock(animation->object.compositor);
    list_move_tail(&parameters, &animation->parameters);
    compositor_unlock(animation->object.compositor);
    parameters_free(&parameters);
    return S_OK;
}

static HRESULT WINAPI animation_ClearParameter(ICompositionAnimation *iface, HSTRING key)
{
    struct animation *animation = impl_from_ICompositionAnimation(iface);
    struct parameter *parameter;
    const WCHAR *name;
    UINT32 length;

    TRACE("iface %p, key %s.\n", iface, debugstr_hstring(key));

    name = WindowsGetStringRawBuffer(key, &length);
    compositor_lock(animation->object.compositor);
    if ((parameter = parameters_find(&animation->parameters, name, length)))
        list_remove(&parameter->entry);
    compositor_unlock(animation->object.compositor);
    if (parameter)
        parameter_free(parameter);
    return S_OK;
}

static HRESULT WINAPI animation_SetReferenceParameter(ICompositionAnimation *iface, HSTRING key, ICompositionObject *value)
{
    struct animation *animation = impl_from_ICompositionAnimation(iface);
    struct object *object;

    TRACE("iface %p, key %s, value %p.\n", iface, debugstr_hstring(key), value);

    if (!value || value->lpVtbl != &composition_object_vtbl)
        return E_INVALIDARG;
    object = impl_from_ICompositionObject(value);
    if (object->compositor != animation->object.compositor)
        return E_INVALIDARG;
    return animation_set_parameter(animation, key, NULL, object);
}

#define ANIMATION_PARAMETER(pfx, iface_type, name, type, kind, ...) \
    static HRESULT WINAPI pfx##_Set##name##Parameter(iface_type *iface, HSTRING key, type value) \
    { \
        const struct value converted = { kind, { __VA_ARGS__ } }; \
        TRACE("iface %p, key %s.\n", iface, debugstr_hstring(key)); \
        return animation_set_parameter(impl_from_##iface_type(iface), key, &converted, NULL); \
    }

#define MATRIX3X2_CELLS(m) m.M11, m.M12, m.M21, m.M22, m.M31, m.M32
#define MATRIX4X4_CELLS(m) m.M11, m.M12, m.M13, m.M14, m.M21, m.M22, m.M23, m.M24, m.M31, m.M32, m.M33, m.M34, m.M41, m.M42, m.M43, m.M44

ANIMATION_PARAMETER(animation, ICompositionAnimation, Color, Color, VALUE_COLOR, value.A, value.R, value.G, value.B)
ANIMATION_PARAMETER(animation, ICompositionAnimation, Matrix3x2, Matrix3x2, VALUE_MATRIX3X2, MATRIX3X2_CELLS(value))
ANIMATION_PARAMETER(animation, ICompositionAnimation, Matrix4x4, Matrix4x4, VALUE_MATRIX4X4, MATRIX4X4_CELLS(value))
ANIMATION_PARAMETER(animation, ICompositionAnimation, Quaternion, Quaternion, VALUE_QUATERNION, value.X, value.Y, value.Z, value.W)
ANIMATION_PARAMETER(animation, ICompositionAnimation, Scalar, FLOAT, VALUE_SCALAR, value)
ANIMATION_PARAMETER(animation, ICompositionAnimation, Vector2, Vector2, VALUE_VECTOR2, value.X, value.Y)
ANIMATION_PARAMETER(animation, ICompositionAnimation, Vector3, Vector3, VALUE_VECTOR3, value.X, value.Y, value.Z)
ANIMATION_PARAMETER(animation, ICompositionAnimation, Vector4, Vector4, VALUE_VECTOR4, value.X, value.Y, value.Z, value.W)

static const ICompositionAnimationVtbl animation_vtbl =
{
    IINSPECTABLE_ENTRIES(animation),
    animation_ClearAllParameters,
    animation_ClearParameter,
    animation_SetColorParameter,
    animation_SetMatrix3x2Parameter,
    animation_SetMatrix4x4Parameter,
    animation_SetQuaternionParameter,
    animation_SetReferenceParameter,
    animation_SetScalarParameter,
    animation_SetVector2Parameter,
    animation_SetVector3Parameter,
    animation_SetVector4Parameter,
};

static HRESULT put_string(struct compositor *compositor, HSTRING *member, HSTRING value)
{
    HSTRING copy, previous;
    HRESULT hr;

    if (FAILED(hr = WindowsDuplicateString(value, &copy)))
        return hr;
    compositor_lock(compositor);
    previous = *member;
    *member = copy;
    compositor_unlock(compositor);
    WindowsDeleteString(previous);
    return S_OK;
}

static HRESULT get_string(struct compositor *compositor, HSTRING *member, HSTRING *value)
{
    HRESULT hr;

    if (!value)
        return E_POINTER;
    compositor_lock(compositor);
    hr = WindowsDuplicateString(*member, value);
    compositor_unlock(compositor);
    return hr;
}

DEFINE_IINSPECTABLE(animation2, ICompositionAnimation2, struct animation)
ANIMATION_PARAMETER(animation2, ICompositionAnimation2, Boolean, boolean, VALUE_BOOLEAN, value ? 1.0f : 0.0f)

static HRESULT WINAPI animation2_get_Target(ICompositionAnimation2 *iface, HSTRING *value)
{
    struct animation *animation = impl_from_ICompositionAnimation2(iface);
    return get_string(animation->object.compositor, &animation->target, value);
}

static HRESULT WINAPI animation2_put_Target(ICompositionAnimation2 *iface, HSTRING value)
{
    struct animation *animation = impl_from_ICompositionAnimation2(iface);
    return put_string(animation->object.compositor, &animation->target, value);
}

static const ICompositionAnimation2Vtbl animation2_vtbl =
{
    IINSPECTABLE_ENTRIES(animation2),
    animation2_SetBooleanParameter,
    animation2_get_Target,
    animation2_put_Target,
};

DEFINE_IINSPECTABLE(expression_animation, IExpressionAnimation, struct animation)

static HRESULT WINAPI expression_animation_get_Expression(IExpressionAnimation *iface, HSTRING *value)
{
    struct animation *animation = impl_from_IExpressionAnimation(iface);
    return get_string(animation->object.compositor, &animation->expression, value);
}

static HRESULT WINAPI expression_animation_put_Expression(IExpressionAnimation *iface, HSTRING value)
{
    struct animation *animation = impl_from_IExpressionAnimation(iface);
    TRACE("iface %p, value %s.\n", iface, debugstr_hstring(value));
    return put_string(animation->object.compositor, &animation->expression, value);
}

static const IExpressionAnimationVtbl expression_animation_vtbl =
{
    IINSPECTABLE_ENTRIES(expression_animation),
    expression_animation_get_Expression,
    expression_animation_put_Expression,
};

DEFINE_IINSPECTABLE(animation_base, ICompositionAnimationBase, struct animation)

static const ICompositionAnimationBaseVtbl animation_base_vtbl = { IINSPECTABLE_ENTRIES(animation_base) };

#define DEFINE_KEY_PROPERTY(name, type, field, valid) \
    static HRESULT WINAPI key_frame_get_##name(IKeyFrameAnimation *iface, type *value) \
    { \
        if (!value) \
            return E_POINTER; \
        *value = impl_from_IKeyFrameAnimation(iface)->field; \
        return S_OK; \
    } \
    static HRESULT WINAPI key_frame_put_##name(IKeyFrameAnimation *iface, type value) \
    { \
        struct animation *animation = impl_from_IKeyFrameAnimation(iface); \
        if (!(valid)) \
            return E_INVALIDARG; \
        compositor_lock(animation->object.compositor); \
        animation->field = value; \
        compositor_unlock(animation->object.compositor); \
        return S_OK; \
    }

#define TICKS_PER_SECOND 10000000
#define MIN_DURATION (TICKS_PER_SECOND / 1000)
#define MAX_DURATION (24 * 24 * 3600 * (INT64)TICKS_PER_SECOND)

DEFINE_IINSPECTABLE(key_frame, IKeyFrameAnimation, struct animation)
DEFINE_KEY_PROPERTY(DelayTime, TimeSpan, delay, value.Duration >= 0 && value.Duration <= MAX_DURATION)
DEFINE_KEY_PROPERTY(Duration, TimeSpan, duration, value.Duration >= MIN_DURATION && value.Duration <= MAX_DURATION)
DEFINE_KEY_PROPERTY(IterationBehavior, AnimationIterationBehavior, iteration, value <= AnimationIterationBehavior_Forever)
DEFINE_KEY_PROPERTY(IterationCount, INT32, iteration_count, value > 0)
DEFINE_KEY_PROPERTY(StopBehavior, AnimationStopBehavior, stop, value <= AnimationStopBehavior_SetToFinalValue)
DEFINE_GET(key_frame, IKeyFrameAnimation, KeyFrameCount, INT32, key_count)

static HRESULT WINAPI key_frame_InsertExpressionKeyFrameWithEasingFunction(IKeyFrameAnimation *iface, FLOAT key, HSTRING value,
        ICompositionEasingFunction *function)
{
    struct expression *expression;
    const WCHAR *text;
    UINT32 length;
    HRESULT hr;

    TRACE("iface %p, key %.8e, value %s, function %p.\n", iface, key, debugstr_hstring(value), function);

    text = WindowsGetStringRawBuffer(value, &length);
    if (FAILED(hr = expression_create(text, length, &expression)))
        return hr;
    if (FAILED(hr = animation_insert(impl_from_IKeyFrameAnimation(iface), key, NULL, expression, function)))
        expression_release(expression);
    return hr;
}

static HRESULT WINAPI key_frame_InsertExpressionKeyFrame(IKeyFrameAnimation *iface, FLOAT key, HSTRING value)
{
    return key_frame_InsertExpressionKeyFrameWithEasingFunction(iface, key, value, NULL);
}

static const IKeyFrameAnimationVtbl key_frame_vtbl =
{
    IINSPECTABLE_ENTRIES(key_frame),
    key_frame_get_DelayTime,
    key_frame_put_DelayTime,
    key_frame_get_Duration,
    key_frame_put_Duration,
    key_frame_get_IterationBehavior,
    key_frame_put_IterationBehavior,
    key_frame_get_IterationCount,
    key_frame_put_IterationCount,
    key_frame_get_KeyFrameCount,
    key_frame_get_StopBehavior,
    key_frame_put_StopBehavior,
    key_frame_InsertExpressionKeyFrame,
    key_frame_InsertExpressionKeyFrameWithEasingFunction,
};

#define DEFINE_KEY_INSERT(pfx, iface_type, type, ...) \
    static HRESULT WINAPI pfx##_InsertKeyFrameWithEasingFunction(iface_type *iface, FLOAT key, type value, ICompositionEasingFunction *function) \
    { \
        const FLOAT values[] = { __VA_ARGS__ }; \
        return animation_insert(impl_from_##iface_type(iface), key, values, NULL, function); \
    } \
    static HRESULT WINAPI pfx##_InsertKeyFrame(iface_type *iface, FLOAT key, type value) \
    { \
        return pfx##_InsertKeyFrameWithEasingFunction(iface, key, value, NULL); \
    }

#define DEFINE_KEY_VTBL(pfx, iface_type) \
    static const iface_type##Vtbl pfx##_vtbl = \
    { \
        IINSPECTABLE_ENTRIES(pfx), \
        pfx##_InsertKeyFrame, \
        pfx##_InsertKeyFrameWithEasingFunction, \
    };

DEFINE_IINSPECTABLE(scalar_frames, IScalarKeyFrameAnimation, struct animation)
DEFINE_KEY_INSERT(scalar_frames, IScalarKeyFrameAnimation, FLOAT, value)
DEFINE_KEY_VTBL(scalar_frames, IScalarKeyFrameAnimation)

DEFINE_IINSPECTABLE(vector2_frames, IVector2KeyFrameAnimation, struct animation)
DEFINE_KEY_INSERT(vector2_frames, IVector2KeyFrameAnimation, Vector2, value.X, value.Y)
DEFINE_KEY_VTBL(vector2_frames, IVector2KeyFrameAnimation)

DEFINE_IINSPECTABLE(vector3_frames, IVector3KeyFrameAnimation, struct animation)
DEFINE_KEY_INSERT(vector3_frames, IVector3KeyFrameAnimation, Vector3, value.X, value.Y, value.Z)
DEFINE_KEY_VTBL(vector3_frames, IVector3KeyFrameAnimation)

DEFINE_IINSPECTABLE(vector4_frames, IVector4KeyFrameAnimation, struct animation)
DEFINE_KEY_INSERT(vector4_frames, IVector4KeyFrameAnimation, Vector4, value.X, value.Y, value.Z, value.W)
DEFINE_KEY_VTBL(vector4_frames, IVector4KeyFrameAnimation)

DEFINE_IINSPECTABLE(quaternion_frames, IQuaternionKeyFrameAnimation, struct animation)
DEFINE_KEY_INSERT(quaternion_frames, IQuaternionKeyFrameAnimation, Quaternion, value.X, value.Y, value.Z, value.W)
DEFINE_KEY_VTBL(quaternion_frames, IQuaternionKeyFrameAnimation)

DEFINE_IINSPECTABLE(color_frames, IColorKeyFrameAnimation, struct animation)
DEFINE_KEY_INSERT(color_frames, IColorKeyFrameAnimation, Color, value.A, value.R, value.G, value.B)
DEFINE_GET(color_frames, IColorKeyFrameAnimation, InterpolationColorSpace, CompositionColorSpace, color_space)

static HRESULT WINAPI color_frames_put_InterpolationColorSpace(IColorKeyFrameAnimation *iface, CompositionColorSpace value)
{
    struct animation *animation = impl_from_IColorKeyFrameAnimation(iface);

    /* FIXME: colors are interpolated in RGB whatever the space is */
    FIXME("iface %p, value %d semi-stub!\n", iface, value);
    compositor_lock(animation->object.compositor);
    animation->color_space = value;
    compositor_unlock(animation->object.compositor);
    return S_OK;
}

static const IColorKeyFrameAnimationVtbl color_frames_vtbl =
{
    IINSPECTABLE_ENTRIES(color_frames),
    color_frames_get_InterpolationColorSpace,
    color_frames_put_InterpolationColorSpace,
    color_frames_InsertKeyFrame,
    color_frames_InsertKeyFrameWithEasingFunction,
};

DEFINE_IINSPECTABLE(boolean_frames, IBooleanKeyFrameAnimation, struct animation)

static HRESULT WINAPI boolean_frames_InsertKeyFrame(IBooleanKeyFrameAnimation *iface, FLOAT key, boolean value)
{
    const FLOAT number = value ? 1.0f : 0.0f;

    return animation_insert(impl_from_IBooleanKeyFrameAnimation(iface), key, &number, NULL, NULL);
}

static const IBooleanKeyFrameAnimationVtbl boolean_frames_vtbl =
{
    IINSPECTABLE_ENTRIES(boolean_frames),
    boolean_frames_InsertKeyFrame,
};

static void *animation_query(struct object *object, REFIID iid)
{
    struct animation *animation = (struct animation *)object;

    if (!iid)
        return animation->is_expression ? (void *)&animation->IExpressionAnimation_iface : (void *)&animation->ICompositionAnimation_iface;
    if (IsEqualGUID(iid, &IID_ICompositionAnimation))
        return &animation->ICompositionAnimation_iface;
    if (IsEqualGUID(iid, &IID_ICompositionAnimation2))
        return &animation->ICompositionAnimation2_iface;
    if (IsEqualGUID(iid, &IID_ICompositionAnimationBase))
        return &animation->ICompositionAnimationBase_iface;
    if (animation->is_expression)
        return IsEqualGUID(iid, &IID_IExpressionAnimation) ? &animation->IExpressionAnimation_iface : NULL;
    if (IsEqualGUID(iid, &IID_IKeyFrameAnimation))
        return &animation->IKeyFrameAnimation_iface;
    if (animation->type == VALUE_SCALAR && IsEqualGUID(iid, &IID_IScalarKeyFrameAnimation))
        return &animation->IScalarKeyFrameAnimation_iface;
    if (animation->type == VALUE_VECTOR2 && IsEqualGUID(iid, &IID_IVector2KeyFrameAnimation))
        return &animation->IVector2KeyFrameAnimation_iface;
    if (animation->type == VALUE_VECTOR3 && IsEqualGUID(iid, &IID_IVector3KeyFrameAnimation))
        return &animation->IVector3KeyFrameAnimation_iface;
    if (animation->type == VALUE_VECTOR4 && IsEqualGUID(iid, &IID_IVector4KeyFrameAnimation))
        return &animation->IVector4KeyFrameAnimation_iface;
    if (animation->type == VALUE_QUATERNION && IsEqualGUID(iid, &IID_IQuaternionKeyFrameAnimation))
        return &animation->IQuaternionKeyFrameAnimation_iface;
    if (animation->type == VALUE_COLOR && IsEqualGUID(iid, &IID_IColorKeyFrameAnimation))
        return &animation->IColorKeyFrameAnimation_iface;
    if (animation->type == VALUE_BOOLEAN && IsEqualGUID(iid, &IID_IBooleanKeyFrameAnimation))
        return &animation->IBooleanKeyFrameAnimation_iface;
    return NULL;
}

static void animation_destroy(struct object *object)
{
    struct animation *animation = (struct animation *)object;
    INT32 i;

    for (i = 0; i < animation->key_count; ++i)
        expression_release(animation->keys[i].expression);
    free(animation->keys);
    parameters_free(&animation->parameters);
    WindowsDeleteString(animation->expression);
    WindowsDeleteString(animation->target);
}

static const struct class_info animation_classes[] =
{
    { RuntimeClass_Windows_UI_Composition_ScalarKeyFrameAnimation, animation_query, animation_destroy },
    { RuntimeClass_Windows_UI_Composition_Vector2KeyFrameAnimation, animation_query, animation_destroy },
    { RuntimeClass_Windows_UI_Composition_Vector3KeyFrameAnimation, animation_query, animation_destroy },
    { RuntimeClass_Windows_UI_Composition_Vector4KeyFrameAnimation, animation_query, animation_destroy },
    { RuntimeClass_Windows_UI_Composition_QuaternionKeyFrameAnimation, animation_query, animation_destroy },
    { RuntimeClass_Windows_UI_Composition_ColorKeyFrameAnimation, animation_query, animation_destroy },
    { RuntimeClass_Windows_UI_Composition_BooleanKeyFrameAnimation, animation_query, animation_destroy },
};

static const struct class_info expression_class =
    { RuntimeClass_Windows_UI_Composition_ExpressionAnimation, animation_query, animation_destroy };

static struct animation *animation_create(struct compositor *compositor, enum value_type type)
{
    struct animation *animation;

    if (!(animation = calloc(1, sizeof(*animation))))
        return NULL;
    object_init(&animation->object, &animation_classes[type], compositor);
    animation->ICompositionAnimation_iface.lpVtbl = &animation_vtbl;
    animation->ICompositionAnimation2_iface.lpVtbl = &animation2_vtbl;
    animation->ICompositionAnimationBase_iface.lpVtbl = &animation_base_vtbl;
    animation->IExpressionAnimation_iface.lpVtbl = &expression_animation_vtbl;
    animation->IKeyFrameAnimation_iface.lpVtbl = &key_frame_vtbl;
    animation->IScalarKeyFrameAnimation_iface.lpVtbl = &scalar_frames_vtbl;
    animation->IVector2KeyFrameAnimation_iface.lpVtbl = &vector2_frames_vtbl;
    animation->IVector3KeyFrameAnimation_iface.lpVtbl = &vector3_frames_vtbl;
    animation->IVector4KeyFrameAnimation_iface.lpVtbl = &vector4_frames_vtbl;
    animation->IQuaternionKeyFrameAnimation_iface.lpVtbl = &quaternion_frames_vtbl;
    animation->IColorKeyFrameAnimation_iface.lpVtbl = &color_frames_vtbl;
    animation->IBooleanKeyFrameAnimation_iface.lpVtbl = &boolean_frames_vtbl;
    list_init(&animation->parameters);
    animation->type = type;
    animation->duration.Duration = MIN_DURATION;
    animation->iteration_count = 1;
    return animation;
}

/* ==================== Batches ==================== */

struct batch
{
    struct object object;
    ICompositionScopedBatch ICompositionScopedBatch_iface;
    ICompositionCommitBatch ICompositionCommitBatch_iface;
    struct list entry;
    struct list handlers;
    LONG64 next_token;
    CompositionBatchTypes types;
    DWORD thread;
    BOOL is_commit;
    BOOL suspended;
    BOOL ended;
    BOOL settled;
    BOOL completed;
    UINT running;
};

struct batch_handler
{
    struct list entry;
    ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs *handler;
    LONG64 token;
};

struct batch_args
{
    struct object object;
    ICompositionBatchCompletedEventArgs ICompositionBatchCompletedEventArgs_iface;
};

DEFINE_IINSPECTABLE(batch_args, ICompositionBatchCompletedEventArgs, struct batch_args)

static const ICompositionBatchCompletedEventArgsVtbl batch_args_vtbl = { IINSPECTABLE_ENTRIES(batch_args) };

static void *batch_args_query(struct object *object, REFIID iid)
{
    if (!iid || IsEqualGUID(iid, &IID_ICompositionBatchCompletedEventArgs))
        return &((struct batch_args *)object)->ICompositionBatchCompletedEventArgs_iface;
    return NULL;
}

static const struct class_info batch_args_class =
{
    RuntimeClass_Windows_UI_Composition_CompositionBatchCompletedEventArgs, batch_args_query, object_destroy_nothing
};

static HRESULT batch_add_handler(struct batch *batch, ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs *handler,
        EventRegistrationToken *token)
{
    struct batch_handler *entry;

    TRACE("batch %p, handler %p, token %p.\n", batch, handler, token);

    if (!handler)
        return E_INVALIDARG;
    if (!token)
        return E_POINTER;
    if (!(entry = malloc(sizeof(*entry))))
        return E_OUTOFMEMORY;
    entry->handler = handler;
    ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs_AddRef(handler);
    compositor_lock(batch->object.compositor);
    token->value = entry->token = ++batch->next_token;
    list_add_tail(&batch->handlers, &entry->entry);
    compositor_unlock(batch->object.compositor);
    return S_OK;
}

static HRESULT batch_remove_handler(struct batch *batch, EventRegistrationToken token)
{
    struct batch_handler *entry, *found = NULL;

    TRACE("batch %p, token %I64d.\n", batch, token.value);

    compositor_lock(batch->object.compositor);
    LIST_FOR_EACH_ENTRY(entry, &batch->handlers, struct batch_handler, entry)
    {
        if (entry->token == token.value)
        {
            found = entry;
            list_remove(&entry->entry);
            break;
        }
    }
    compositor_unlock(batch->object.compositor);
    if (found)
    {
        ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs_Release(found->handler);
        free(found);
    }
    return S_OK;
}

static HRESULT batch_set_suspended(struct batch *batch, BOOL suspended)
{
    HRESULT hr;

    TRACE("batch %p, suspended %d.\n", batch, suspended);

    compositor_lock(batch->object.compositor);
    if (SUCCEEDED(hr = batch->ended ? E_ILLEGAL_METHOD_CALL : S_OK))
        batch->suspended = suspended;
    compositor_unlock(batch->object.compositor);
    return hr;
}

static HRESULT batch_get_state(struct batch *batch, BOOL active, boolean *value)
{
    if (!value)
        return E_POINTER;
    compositor_lock(batch->object.compositor);
    *value = active ? !batch->ended && !batch->suspended : !!batch->ended;
    compositor_unlock(batch->object.compositor);
    return S_OK;
}

#define DEFINE_BATCH(pfx, iface_type) \
    static HRESULT WINAPI pfx##_get_IsActive(iface_type *iface, boolean *value) \
    { return batch_get_state(impl_from_##iface_type(iface), TRUE, value); } \
    static HRESULT WINAPI pfx##_get_IsEnded(iface_type *iface, boolean *value) \
    { return batch_get_state(impl_from_##iface_type(iface), FALSE, value); } \
    static HRESULT WINAPI pfx##_add_Completed(iface_type *iface, \
            ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs *handler, EventRegistrationToken *token) \
    { return batch_add_handler(impl_from_##iface_type(iface), handler, token); } \
    static HRESULT WINAPI pfx##_remove_Completed(iface_type *iface, EventRegistrationToken token) \
    { return batch_remove_handler(impl_from_##iface_type(iface), token); }

DEFINE_IINSPECTABLE(scoped_batch, ICompositionScopedBatch, struct batch)
DEFINE_BATCH(scoped_batch, ICompositionScopedBatch)

DEFINE_IINSPECTABLE(commit_batch, ICompositionCommitBatch, struct batch)
DEFINE_BATCH(commit_batch, ICompositionCommitBatch)

/* An ended batch stays referenced by the list of the compositor until it completes. */
static HRESULT WINAPI scoped_batch_End(ICompositionScopedBatch *iface)
{
    struct batch *batch = impl_from_ICompositionScopedBatch(iface);
    struct compositor *compositor = batch->object.compositor;

    TRACE("iface %p.\n", iface);

    compositor_lock(compositor);
    if (batch->ended)
    {
        compositor_unlock(compositor);
        return E_ILLEGAL_METHOD_CALL;
    }
    batch->ended = TRUE;
    object_AddRef(&batch->object);
    compositor_unlock_changed(compositor);
    return S_OK;
}

static HRESULT WINAPI scoped_batch_Resume(ICompositionScopedBatch *iface)
{
    return batch_set_suspended(impl_from_ICompositionScopedBatch(iface), FALSE);
}

static HRESULT WINAPI scoped_batch_Suspend(ICompositionScopedBatch *iface)
{
    return batch_set_suspended(impl_from_ICompositionScopedBatch(iface), TRUE);
}

static const ICompositionScopedBatchVtbl scoped_batch_vtbl =
{
    IINSPECTABLE_ENTRIES(scoped_batch),
    scoped_batch_get_IsActive,
    scoped_batch_get_IsEnded,
    scoped_batch_End,
    scoped_batch_Resume,
    scoped_batch_Suspend,
    scoped_batch_add_Completed,
    scoped_batch_remove_Completed,
};

static const ICompositionCommitBatchVtbl commit_batch_vtbl =
{
    IINSPECTABLE_ENTRIES(commit_batch),
    commit_batch_get_IsActive,
    commit_batch_get_IsEnded,
    commit_batch_add_Completed,
    commit_batch_remove_Completed,
};

static void *batch_query(struct object *object, REFIID iid)
{
    struct batch *batch = (struct batch *)object;

    if (batch->is_commit)
        return !iid || IsEqualGUID(iid, &IID_ICompositionCommitBatch) ? &batch->ICompositionCommitBatch_iface : NULL;
    return !iid || IsEqualGUID(iid, &IID_ICompositionScopedBatch) ? &batch->ICompositionScopedBatch_iface : NULL;
}

static void batch_destroy(struct object *object)
{
    struct batch *batch = (struct batch *)object;
    struct batch_handler *entry, *next;

    compositor_lock(object->compositor);
    list_remove(&batch->entry);
    compositor_unlock(object->compositor);
    LIST_FOR_EACH_ENTRY_SAFE(entry, next, &batch->handlers, struct batch_handler, entry)
    {
        ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs_Release(entry->handler);
        free(entry);
    }
}

static const struct class_info scoped_batch_class = { RuntimeClass_Windows_UI_Composition_CompositionScopedBatch, batch_query, batch_destroy };
static const struct class_info commit_batch_class = { RuntimeClass_Windows_UI_Composition_CompositionCommitBatch, batch_query, batch_destroy };

/* Called with the compositor locked. */
static struct batch *batch_create(struct compositor *compositor, BOOL is_commit, CompositionBatchTypes types)
{
    struct batch *batch;

    if (!(batch = calloc(1, sizeof(*batch))))
        return NULL;
    object_init(&batch->object, is_commit ? &commit_batch_class : &scoped_batch_class, compositor);
    batch->ICompositionScopedBatch_iface.lpVtbl = &scoped_batch_vtbl;
    batch->ICompositionCommitBatch_iface.lpVtbl = &commit_batch_vtbl;
    list_init(&batch->handlers);
    batch->types = types;
    batch->thread = GetCurrentThreadId();
    batch->is_commit = is_commit;
    list_add_tail(&compositor->batches, &batch->entry);
    return batch;
}

static void batch_invoke(struct object *object)
{
    struct batch *batch = (struct batch *)object;
    ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs **handlers = NULL;
    struct batch_handler *entry;
    struct batch_args *args;
    UINT count, i = 0;

    if (!(args = calloc(1, sizeof(*args))))
        return;
    object_init(&args->object, &batch_args_class, batch->object.compositor);
    args->ICompositionBatchCompletedEventArgs_iface.lpVtbl = &batch_args_vtbl;

    compositor_lock(batch->object.compositor);
    if ((count = list_count(&batch->handlers)) && (handlers = calloc(count, sizeof(*handlers))))
    {
        LIST_FOR_EACH_ENTRY(entry, &batch->handlers, struct batch_handler, entry)
        {
            handlers[i] = entry->handler;
            ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs_AddRef(handlers[i++]);
        }
    }
    compositor_unlock(batch->object.compositor);

    TRACE("batch %p completed, %u handlers.\n", batch, count);
    for (i = 0; handlers && i < count; ++i)
    {
        ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs_Invoke(handlers[i], batch->object.class->query(&batch->object, NULL),
                &args->ICompositionBatchCompletedEventArgs_iface);
        ITypedEventHandler_IInspectable_CompositionBatchCompletedEventArgs_Release(handlers[i]);
    }
    free(handlers);
    object_Release(&args->object);
}

struct callback
{
    IDispatcherQueueHandler IDispatcherQueueHandler_iface;
    LONG ref;
    void (*routine)(struct object *object);
    struct object *object;
};

static inline struct callback *impl_from_IDispatcherQueueHandler(IDispatcherQueueHandler *iface)
{
    return CONTAINING_RECORD(iface, struct callback, IDispatcherQueueHandler_iface);
}

static HRESULT WINAPI callback_QueryInterface(IDispatcherQueueHandler *iface, REFIID iid, void **out)
{
    if (!out)
        return E_POINTER;
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IAgileObject) || IsEqualGUID(iid, &IID_IDispatcherQueueHandler))
    {
        IDispatcherQueueHandler_AddRef(iface);
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI callback_AddRef(IDispatcherQueueHandler *iface)
{
    return InterlockedIncrement(&impl_from_IDispatcherQueueHandler(iface)->ref);
}

static ULONG WINAPI callback_Release(IDispatcherQueueHandler *iface)
{
    struct callback *callback = impl_from_IDispatcherQueueHandler(iface);
    ULONG ref = InterlockedDecrement(&callback->ref);

    if (!ref)
    {
        object_Release(callback->object);
        free(callback);
    }
    return ref;
}

static HRESULT WINAPI callback_Invoke(IDispatcherQueueHandler *iface)
{
    struct callback *callback = impl_from_IDispatcherQueueHandler(iface);

    callback->routine(callback->object);
    return S_OK;
}

static const IDispatcherQueueHandlerVtbl callback_vtbl =
{
    callback_QueryInterface,
    callback_AddRef,
    callback_Release,
    callback_Invoke,
};

/* Runs a routine on the thread of the compositor, or at once when its dispatcher queue has shut down. */
static void compositor_post(struct compositor *compositor, void (*routine)(struct object *object), struct object *object)
{
    struct callback *callback;
    boolean queued = FALSE;

    if (compositor->queue && (callback = malloc(sizeof(*callback))))
    {
        callback->IDispatcherQueueHandler_iface.lpVtbl = &callback_vtbl;
        callback->ref = 1;
        callback->routine = routine;
        callback->object = object;
        object_AddRef(object);
        if (FAILED(IDispatcherQueue_TryEnqueue(compositor->queue, &callback->IDispatcherQueueHandler_iface, &queued)))
            queued = FALSE;
        IDispatcherQueueHandler_Release(&callback->IDispatcherQueueHandler_iface);
    }
    if (!queued)
        routine(object);
}

static void batch_raise(struct batch *batch)
{
    compositor_post(batch->object.compositor, batch_invoke, &batch->object);
}

/* Called with the compositor locked; the caller raises the event of a batch that is ready, then releases it. */
static BOOL batch_ready(struct batch *batch)
{
    if (batch->completed || !batch->settled || batch->running)
        return FALSE;
    batch->completed = TRUE;
    return TRUE;
}

/* ==================== Running animations ==================== */

struct run
{
    LONG ref;
    struct list entry;
    struct list commit_entry;
    struct object *object;
    struct compositor *compositor;
    const struct property *property;
    UINT first;
    UINT count;
    UINT64 serial;
    PTP_TIMER timer;
    BOOL finishing;
    BOOL committed;
    INT64 start;
    INT64 delay;
    INT64 duration;
    INT32 iterations;
    AnimationStopBehavior stop;
    BOOL driven;
    BOOL live;
    struct list drive_entry;
    struct list parameters;
    struct value starting;
    FLOAT initial[4];
    struct batch **batches;
    UINT batch_count;
    UINT key_count;
    struct key keys[1];
};

struct property_set
{
    struct object object;
    ICompositionPropertySet ICompositionPropertySet_iface;
    ICompositionPropertySet2 ICompositionPropertySet2_iface;
    struct list entries;
};

/* What the program gave a property that an animation took over. Its getters keep to that value. */
struct shadow
{
    struct list entry;
    const char *field;
    BOOL ending;
    BYTE data[16 * sizeof(FLOAT)];
};

/* An expression that keeps a property up to date. */
struct binding
{
    struct list entry;
    struct list compositor_entry;
    struct object *object;
    struct compositor *compositor;
    const struct property *property;
    UINT first;
    UINT count;
    UINT64 pass;
    struct expression *expression;
    struct list parameters;
    struct value starting;
    BOOL feedback;
    BOOL evaluated;
    struct value *inputs;
    UINT input_count;
};

static INT64 current_ticks(void)
{
    LARGE_INTEGER counter, frequency;

    QueryPerformanceCounter(&counter);
    QueryPerformanceFrequency(&frequency);
    return counter.QuadPart / frequency.QuadPart * TICKS_PER_SECOND +
            counter.QuadPart % frequency.QuadPart * TICKS_PER_SECOND / frequency.QuadPart;
}

static void *property_field(struct object *object, const struct property *property)
{
    return property->data ? property->data : (char *)object + property->offset;
}

static void property_load(const void *field, enum value_type type, FLOAT *value)
{
    const Color *color = field;

    if (type == VALUE_COLOR)
    {
        value[0] = color->A;
        value[1] = color->R;
        value[2] = color->G;
        value[3] = color->B;
        return;
    }
    memcpy(value, field, value_components[type] * sizeof(*value));
}

static void property_read(struct object *object, const struct property *property, FLOAT *value)
{
    property_load(property_field(object, property), property->type, value);
}

static BYTE color_channel(FLOAT value)
{
    return value <= 0.0f ? 0 : value >= 255.0f ? 255 : (BYTE)(value + 0.5f);
}

static void property_write(struct object *object, const struct property *property, const FLOAT *value)
{
    void *field = property_field(object, property);
    Color *color = field;

    if (property->type == VALUE_COLOR)
    {
        color->A = color_channel(value[0]);
        color->R = color_channel(value[1]);
        color->G = color_channel(value[2]);
        color->B = color_channel(value[3]);
        if (!property->data)
            ((struct brush *)object)->color_drawn = FALSE;
        return;
    }
    memcpy(field, value, value_components[property->type] * sizeof(*value));
}

static FLOAT bezier_ease(const Vector2 points[2], FLOAT x)
{
    const FLOAT x1 = min(max(points[0].X, 0.0f), 1.0f), x2 = min(max(points[1].X, 0.0f), 1.0f);
    FLOAT low = 0.0f, high = 1.0f, t = x, u;
    UINT i;

    for (i = 0; i < 24; ++i)
    {
        t = (low + high) / 2.0f;
        u = 1.0f - t;
        if (3.0f * u * u * t * x1 + 3.0f * u * t * t * x2 + t * t * t < x)
            low = t;
        else
            high = t;
    }
    u = 1.0f - t;
    return 3.0f * u * u * t * points[0].Y + 3.0f * u * t * t * points[1].Y + t * t * t;
}

static UINT step_divisions(const struct ease *ease)
{
    INT64 levels = (INT64)ease->last_step - ease->first_step + 1 - !!ease->first_single - !!ease->last_single;

    return (UINT)min(max(levels, 1), MAXLONG);
}

/* FIXME: every step lasts equally long, single frame steps aside; Microsoft documents neither the timing nor the defaults */
static FLOAT step_ease(const struct ease *ease, FLOAT x)
{
    INT64 step = (INT64)((double)x * step_divisions(ease)) + ease->first_step + !!ease->first_single;

    return (FLOAT)min(step, ease->last_step) / ease->steps;
}

static FLOAT run_sample(const struct run *run, UINT component, FLOAT progress)
{
    const struct key *key, *next;
    FLOAT position;
    UINT i = 0;

    while (i + 1 < run->key_count && run->keys[i + 1].progress <= progress)
        ++i;
    key = &run->keys[i];
    if (i + 1 == run->key_count || progress <= key->progress)
        return key->value[component];
    next = key + 1;
    position = (progress - key->progress) / (next->progress - key->progress);
    if (next->ease.type == EASE_BEZIER)
        position = bezier_ease(next->ease.points, position);
    else if (next->ease.type == EASE_STEPS)
        position = step_ease(&next->ease, position);
    else if (next->ease.type == EASE_HOLD)
        position = 0.0f;
    return key->value[component] + (next->value[component] - key->value[component]) * position;
}

static INT64 run_length(const struct run *run)
{
    return run->iterations > MAXLONGLONG / 2 / run->duration ? MAXLONGLONG / 2 : run->iterations * run->duration;
}

static FLOAT run_value(const struct run *run, UINT component, INT64 now)
{
    INT64 time = run->committed ? now - run->start - run->delay : -1;

    if (time < 0)
        return run->initial[component];
    if (run->iterations && time >= run_length(run))
        return run->keys[run->key_count - 1].value[component];
    return run_sample(run, component, (FLOAT)((double)(time % run->duration) / (double)run->duration));
}

static void run_store(struct run *run, AnimationStopBehavior behavior)
{
    const INT64 now = current_ticks();
    FLOAT value[4];
    UINT i;

    property_read(run->object, run->property, value);
    for (i = 0; i < run->count; ++i)
    {
        if (behavior == AnimationStopBehavior_SetToInitialValue)
            value[run->first + i] = run->keys[0].value[i];
        else if (behavior == AnimationStopBehavior_SetToFinalValue)
            value[run->first + i] = run->keys[run->key_count - 1].value[i];
        else
            value[run->first + i] = run_value(run, i, now);
    }
    property_write(run->object, run->property, value);
}

static void run_release(struct run *run)
{
    struct compositor *compositor = run->compositor;
    UINT i;

    if (InterlockedDecrement(&run->ref))
        return;
    for (i = 0; run->live && i < run->key_count; ++i)
        expression_release(run->keys[i].expression);
    parameters_free(&run->parameters);
    free(run->batches);
    free(run);
    compositor_release(compositor);
}

/* Called with the compositor locked. Every callback of the timer that is due owns a reference. */
static void run_arm(struct run *run, FILETIME *due)
{
    if (!SetThreadpoolTimerEx(run->timer, due, 0, 0))
        InterlockedIncrement(&run->ref);
}

/* Detaches a run from its object with the compositor locked. The timer then does the accounting of its batches. */
static void run_disconnect(struct run *run)
{
    FILETIME due = { 0 };

    run->object = NULL;
    list_remove(&run->entry);
    list_remove(&run->commit_entry);
    list_init(&run->commit_entry);
    list_remove(&run->drive_entry);
    list_init(&run->drive_entry);
    if (!run->finishing)
        run_arm(run, &due);
}

/* Detaches a binding from its object with the compositor locked. Its references go away with the lock. */
static void binding_disconnect(struct binding *binding)
{
    binding->object = NULL;
    list_remove(&binding->entry);
    list_remove(&binding->compositor_entry);
    list_add_tail(&binding->compositor->garbage, &binding->compositor_entry);
}

static void bindings_free(struct list *bindings)
{
    struct binding *binding, *next;

    LIST_FOR_EACH_ENTRY_SAFE(binding, next, bindings, struct binding, compositor_entry)
    {
        list_remove(&binding->compositor_entry);
        expression_release(binding->expression);
        parameters_free(&binding->parameters);
        free(binding->inputs);
        free(binding);
    }
}

static BOOL property_overlaps(struct object *object, const struct property *property, UINT first, UINT count, const char *field, SIZE_T size)
{
    const char *start = property_field(object, property), *end;

    if (property->type == VALUE_COLOR)
        end = start + sizeof(Color);
    else
    {
        start += first * sizeof(FLOAT);
        end = start + count * sizeof(FLOAT);
    }
    return start < field + size && field < end;
}

static void object_end_animations(struct object *object, const void *field, SIZE_T size)
{
    struct binding *binding, *next_binding;
    struct run *run, *next;

    LIST_FOR_EACH_ENTRY_SAFE(run, next, &object->runs, struct run, entry)
        if (property_overlaps(object, run->property, run->first, run->count, field, size))
            run_disconnect(run);
    LIST_FOR_EACH_ENTRY_SAFE(binding, next_binding, &object->bindings, struct binding, entry)
        if (property_overlaps(object, binding->property, binding->first, binding->count, field, size))
            binding_disconnect(binding);
}

static SIZE_T property_size(const struct property *property)
{
    return property->type == VALUE_COLOR ? sizeof(Color) : value_components[property->type] * sizeof(FLOAT);
}

static struct shadow *shadow_find(struct object *object, const void *field)
{
    struct shadow *shadow;

    LIST_FOR_EACH_ENTRY(shadow, &object->shadows, struct shadow, entry)
        if (shadow->field == field)
            return shadow;
    return NULL;
}

static void shadow_free(struct shadow *shadow)
{
    list_remove(&shadow->entry);
    free(shadow);
}

/* Called with the compositor locked, before an animation writes the property. */
static BOOL object_keep_value(struct object *object, const struct property *property)
{
    const void *field = property_field(object, property);
    struct shadow *shadow;

    if (!(shadow = shadow_find(object, field)))
    {
        if (!(shadow = malloc(sizeof(*shadow))))
            return FALSE;
        shadow->field = field;
        memcpy(shadow->data, field, property_size(property));
        list_add_tail(&object->shadows, &shadow->entry);
    }
    shadow->ending = FALSE;
    return TRUE;
}

static void object_read(struct object *object, const void *field, void *value, SIZE_T size)
{
    struct shadow *shadow;

    compositor_lock(object->compositor);
    shadow = shadow_find(object, field);
    memcpy(value, shadow ? shadow->data : field, size);
    compositor_unlock(object->compositor);
}

/* The program sees the last value of an animation once its thread hears of the end. */
static void object_settle(struct object *object)
{
    struct shadow *shadow, *next;

    compositor_lock(object->compositor);
    LIST_FOR_EACH_ENTRY_SAFE(shadow, next, &object->shadows, struct shadow, entry)
        if (shadow->ending)
            shadow_free(shadow);
    compositor_unlock(object->compositor);
}

static void object_settle_all(struct object *object)
{
    object_settle(object);
    if (object->properties)
        object_settle(&object->properties->object);
}

static void object_free_shadows(struct object *object)
{
    struct shadow *shadow, *next;

    LIST_FOR_EACH_ENTRY_SAFE(shadow, next, &object->shadows, struct shadow, entry)
        shadow_free(shadow);
}

/* The program takes a property back. */
static void object_disconnect(struct object *object, const void *field, SIZE_T size)
{
    struct shadow *shadow;

    object_end_animations(object, field, size);
    if ((shadow = shadow_find(object, field)))
        shadow_free(shadow);
}

/* Ends the animations of an object that the program gave up and releases its parts; the values stay as they are. */
static void object_abandon(struct object *object)
{
    struct object *const parts[] = { object, object->properties ? &object->properties->object : NULL };
    struct binding *binding, *next_binding;
    struct run *run, *next;
    UINT i;

    compositor_lock(object->compositor);
    if (object->class->abandon)
        object->class->abandon(object);
    for (i = 0; i < ARRAY_SIZE(parts) && parts[i]; ++i)
    {
        LIST_FOR_EACH_ENTRY_SAFE(run, next, &parts[i]->runs, struct run, entry)
        {
            run_store(run, AnimationStopBehavior_LeaveCurrentValue);
            run_disconnect(run);
        }
        LIST_FOR_EACH_ENTRY_SAFE(binding, next_binding, &parts[i]->bindings, struct binding, entry)
            binding_disconnect(binding);
    }
    compositor_unlock(object->compositor);
}

static struct run *run_find(struct object *object, const FLOAT *field, UINT *component)
{
    struct run *run;

    LIST_FOR_EACH_ENTRY(run, &object->runs, struct run, entry)
    {
        const FLOAT *start = (const FLOAT *)property_field(object, run->property) + run->first;

        if (run->property->type != VALUE_COLOR && !run->driven &&
                field >= start && field < start + run->count)
        {
            *component = field - start;
            return run;
        }
    }
    return NULL;
}

static const struct property *property_set_find(struct object **object, const WCHAR *name, UINT length);

/* Waits for frames; the second one started after this call. */
static void wait_frame(UINT count)
{
    static HRESULT (WINAPI *flush)(void);

    if (!flush)
        flush = (void *)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    while (count--)
        if (!flush || FAILED(flush()))
            Sleep(1000 / 60);
}

static void CALLBACK run_timer(PTP_CALLBACK_INSTANCE instance, void *context, PTP_TIMER timer)
{
    struct run *run = context;
    struct object *object = NULL;
    struct shadow *shadow;
    BOOL disconnected;
    UINT i;

    compositor_lock(run->compositor);
    if (run->finishing)
    {
        compositor_unlock(run->compositor);
        run_release(run);
        return;
    }
    disconnected = !run->object;
    run->finishing = TRUE;
    compositor_unlock(run->compositor);
    if (!disconnected)
        wait_frame(2);

    compositor_lock(run->compositor);
    if (run->object)
    {
        object = run->object;
        run_store(run, run->stop == AnimationStopBehavior_SetToInitialValue ? run->stop : AnimationStopBehavior_SetToFinalValue);
        run_disconnect(run);
        if ((shadow = shadow_find(object, property_field(object, run->property))))
            shadow->ending = TRUE;
        if (object->outer)
            object = object->outer;
        if (InterlockedIncrement(&object->ref) == 1)
        {
            InterlockedDecrement(&object->ref);
            object = NULL;
        }
        if (!run->compositor->pending &&
                (run->driven || run->stop == AnimationStopBehavior_SetToInitialValue || !list_empty(&run->compositor->bindings)))
            compositor_commit(run->compositor);
    }
    for (i = 0; i < run->batch_count; ++i)
    {
        --run->batches[i]->running;
        if (!batch_ready(run->batches[i]))
        {
            compositor_unlock(run->compositor);
            object_Release(&run->batches[i]->object);
            compositor_lock(run->compositor);
            run->batches[i] = NULL;
        }
    }
    compositor_unlock(run->compositor);
    if (object)
    {
        compositor_post(run->compositor, object_settle_all, object);
        object_Release(object);
    }
    for (i = 0; i < run->batch_count; ++i)
    {
        if (!run->batches[i])
            continue;
        batch_raise(run->batches[i]);
        object_Release(&run->batches[i]->object);
    }
    if (SetThreadpoolTimerEx(timer, NULL, 0, 0))
        run_release(run);
    CloseThreadpoolTimer(timer);
    run_release(run);
    run_release(run);
}

#define ANIMATION_SEGMENTS (DCOMP_ANIM_MAX_SEGMENTS - 2)

static HRESULT run_add_segment(const struct run *run, UINT component, FLOAT scale, FLOAT bias, double seconds, FLOAT start, FLOAT end,
        BOOL hold, IDCompositionAnimation *animation)
{
    const double length = ((double)end - start) * seconds;
    double y[4];
    UINT i;

    if (length <= 0.0)
        return S_OK;
    if (hold)
        return animation->lpVtbl->AddCubic(animation, start * seconds, run_sample(run, component, (start + end) / 2.0f) * scale + bias,
                0.0f, 0.0f, 0.0f);
    for (i = 0; i < 4; ++i)
        y[i] = run_sample(run, component, i == 3 ? end : start + (end - start) * i / 3.0f) * (double)scale + bias;
    return animation->lpVtbl->AddCubic(animation, start * seconds, (float)y[0],
            (float)((-11.0 * y[0] + 18.0 * y[1] - 9.0 * y[2] + 2.0 * y[3]) / 2.0 / length),
            (float)((18.0 * y[0] - 45.0 * y[1] + 36.0 * y[2] - 9.0 * y[3]) / 2.0 / length / length),
            (float)((-9.0 * y[0] + 27.0 * y[1] - 27.0 * y[2] + 9.0 * y[3]) / 2.0 / length / length / length));
}

/* Describes scale * value + bias to DirectComposition. */
static HRESULT run_describe(const struct run *run, UINT component, FLOAT scale, FLOAT bias, IDCompositionAnimation **out)
{
    IDCompositionDesktopDevice *device = run->compositor->device;
    const double seconds = (double)run->duration / TICKS_PER_SECOND;
    UINT i, j, pieces, curves = 0, segments = run->key_count - 1;
    const struct key *last = &run->keys[run->key_count - 1];
    IDCompositionAnimation *animation;
    LARGE_INTEGER begin, frequency;
    BOOL stepped = FALSE;
    HRESULT hr;

    if (FAILED(hr = device->lpVtbl->CreateAnimation(device, &animation)))
        return hr;
    if (run->delay)
    {
        QueryPerformanceCounter(&begin);
        QueryPerformanceFrequency(&frequency);
        begin.QuadPart += (LONGLONG)((double)run->delay / TICKS_PER_SECOND * (double)frequency.QuadPart);
        hr = animation->lpVtbl->SetAbsoluteBeginTime(animation, begin);
    }
    for (i = 1; i < run->key_count; ++i)
    {
        const struct ease *ease = &run->keys[i].ease;

        if (ease->type == EASE_BEZIER)
            ++curves;
        else if (ease->type == EASE_STEPS)
        {
            stepped = TRUE;
            segments += min(step_divisions(ease), ANIMATION_SEGMENTS + 1) - 1;
        }
        else if (ease->type == EASE_HOLD)
            stepped = TRUE;
    }
    if (last->progress < 1.0f)
        ++segments;
    if (segments > ANIMATION_SEGMENTS)
    {
        FIXME("%u pieces are approximated by the %u that DWM takes.\n", segments, ANIMATION_SEGMENTS);
        for (i = 0; SUCCEEDED(hr) && i < ANIMATION_SEGMENTS; ++i)
            hr = run_add_segment(run, component, scale, bias, seconds, (FLOAT)i / ANIMATION_SEGMENTS, (FLOAT)(i + 1) / ANIMATION_SEGMENTS,
                    stepped, animation);
    }
    else
    {
        pieces = curves ? min(4, 1 + (ANIMATION_SEGMENTS - segments) / curves) : 1;
        for (i = 1; SUCCEEDED(hr) && i < run->key_count; ++i)
        {
            const FLOAT start = run->keys[i - 1].progress, length = run->keys[i].progress - start;
            const struct ease *ease = &run->keys[i].ease;
            const UINT count = ease->type == EASE_BEZIER ? pieces : ease->type == EASE_STEPS ? step_divisions(ease) : 1;

            for (j = 0; SUCCEEDED(hr) && j < count; ++j)
                hr = run_add_segment(run, component, scale, bias, seconds, start + length * j / count,
                        j + 1 == count ? run->keys[i].progress : start + length * (j + 1) / count, ease->type >= EASE_STEPS, animation);
        }
        if (SUCCEEDED(hr) && last->progress < 1.0f)
            hr = run_add_segment(run, component, scale, bias, seconds, last->progress, 1.0f, TRUE, animation);
    }
    if (SUCCEEDED(hr) && run->iterations != 1)
        hr = animation->lpVtbl->AddRepeat(animation, seconds, seconds);
    if (SUCCEEDED(hr) && run->iterations)
        hr = animation->lpVtbl->End(animation, (double)run_length(run) / TICKS_PER_SECOND, last->value[component] * scale + bias);
    if (FAILED(hr))
    {
        animation->lpVtbl->Release(animation);
        return hr;
    }
    *out = animation;
    return S_OK;
}

/* Finds a property by its name, first of the class and then of the property set, which then is the object. */
static const struct property *find_property(struct object **object, const WCHAR *name, UINT length)
{
    const struct property *property;

    for (property = (*object)->class->properties; property && property->name; ++property)
        if (wcslen(property->name) == length && !_wcsnicmp(property->name, name, length))
            return property;
    return property_set_find(object, name, length);
}

static const struct property *object_find_property(struct object **object, HSTRING name, UINT *first, UINT *count)
{
    static const WCHAR letters[] = L"xyzw";
    const struct property *property;
    const WCHAR *text, *suffix, *letter;
    UINT32 length, base, i;

    text = WindowsGetStringRawBuffer(name, &length);
    for (base = 0; base < length && text[base] != '.'; ++base)
        ;
    if (!(property = find_property(object, text, base)))
        return NULL;
    *first = 0;
    *count = value_components[property->type];
    if (base == length)
        return property;
    suffix = text + base + 1;
    length -= base + 1;
    if (property->type >= VALUE_QUATERNION || !length || length > *count)
        return NULL;
    for (i = 0; i < length; ++i)
    {
        if (!(letter = suffix[i] ? wcschr(letters, towlower(suffix[i])) : NULL) || (UINT)(letter - letters) >= *count)
            return NULL;
        if (!i)
            *first = letter - letters;
        else if ((UINT)(letter - letters) != *first + i)
            return NULL;
    }
    *count = length;
    return property;
}

/* ==================== Expressions ==================== */

struct resolution
{
    struct object *object;
    const struct property *property;
    UINT first;
    UINT count;
    const struct list *parameters;
    const struct value *starting;
    struct binding *binding;
    UINT inputs;
    BOOL feedback;
    BOOL changed;
};

static void binding_update(struct binding *binding);

/* Gives what the compositor shows of a property at the moment. */
static void object_get_value(struct object *object, const struct property *property, struct value *value)
{
    struct compositor *compositor = object->compositor;
    const INT64 now = current_ticks();
    struct binding *binding;
    struct run *run;
    UINT i;

    LIST_FOR_EACH_ENTRY(binding, &object->bindings, struct binding, entry)
        if (binding->property == property)
            binding_update(binding);
    value->type = property->type;
    property_read(object, property, value->v);
    LIST_FOR_EACH_ENTRY(run, &object->runs, struct run, entry)
    {
        if (run->property != property)
            continue;
        for (i = 0; i < run->count; ++i)
            value->v[run->first + i] = run_value(run, i, now);
        if (run->committed && (!run->iterations || now < run->start + run->delay + run_length(run)))
            compositor->animated = TRUE;
    }
}

static void value_take(struct value *value, UINT first, UINT count)
{
    static const enum value_type types[] = { VALUE_SCALAR, VALUE_VECTOR2, VALUE_VECTOR3 };

    if (count == value_components[value->type])
        return;
    memmove(value->v, &value->v[first], count * sizeof(*value->v));
    value->type = types[count - 1];
}

/* Moves to the next part of a dotted name and gives its length. */
static UINT next_part(const WCHAR *name, UINT length, UINT *position)
{
    UINT end;

    while (*position < length && (name[*position] == '.' || iswspace(name[*position])))
        ++*position;
    for (end = *position; end < length && name[end] != '.' && !iswspace(name[end]); ++end)
        ;
    return end - *position;
}

static BOOL is_word(const WCHAR *name, UINT length, const WCHAR *word)
{
    return wcslen(word) == length && !_wcsnicmp(name, word, length);
}

/* Remembers what an expression read, to notice a change. */
static BOOL resolution_record(struct resolution *resolution, const struct value *value)
{
    struct binding *binding = resolution->binding;
    const UINT index = resolution->inputs++, cells = value_components[value->type];
    struct value *inputs;

    if (!binding)
        return TRUE;
    if (index == binding->input_count)
    {
        if (!(inputs = realloc(binding->inputs, (index + 1) * sizeof(*inputs))))
            return FALSE;
        binding->inputs = inputs;
        ++binding->input_count;
        resolution->changed = TRUE;
    }
    else if (binding->inputs[index].type == value->type && !memcmp(binding->inputs[index].v, value->v, cells * sizeof(*value->v)))
        return TRUE;
    resolution->changed = TRUE;
    binding->inputs[index] = *value;
    return TRUE;
}

static BOOL resolve_name(void *context, const WCHAR *name, UINT length, struct value *value, UINT *used)
{
    struct resolution *resolution = context;
    struct object *object = resolution->object;
    const struct property *property;
    struct parameter *parameter;
    UINT position = 0, part;

    part = next_part(name, length, &position);
    if (is_word(name + position, part, L"this"))
    {
        position += part;
        part = next_part(name, length, &position);
        *used = position + part;
        if (is_word(name + position, part, L"StartingValue") || is_word(name + position, part, L"FinalValue"))
        {
            if (is_word(name + position, part, L"FinalValue") && resolution->count != value_components[resolution->property->type])
                return FALSE;
            *value = *resolution->starting;
            return TRUE;
        }
        if (is_word(name + position, part, L"CurrentValue"))
        {
            object_get_value(object, resolution->property, value);
            value_take(value, resolution->first, resolution->count);
            resolution->feedback = TRUE;
            return TRUE;
        }
        if (!is_word(name + position, part, L"Target"))
            return FALSE;
    }
    else
    {
        if (!(parameter = parameters_find(resolution->parameters, name + position, part)))
            return FALSE;
        *used = position + part;
        if (!parameter->object)
        {
            *value = parameter->value;
            return TRUE;
        }
        object = parameter->object;
    }
    position += part;
    part = next_part(name, length, &position);
    *used = position + part;
    if (!(property = find_property(&object, name + position, part)))
        return FALSE;
    if (property->flags & PROPERTY_MISSING)
        FIXME("the property %s always has its first value.\n", debugstr_w(property->name));
    object_get_value(object, property, value);
    if (object == resolution->object && property == resolution->property)
    {
        resolution->feedback = TRUE;
        return TRUE;
    }
    return resolution_record(resolution, value);
}

static BOOL value_fits(const struct value *value, enum value_type type, UINT count)
{
    if (count == value_components[type])
        return value->type == type;
    return value_components[value->type] == count && value->type != VALUE_BOOLEAN;
}

static BOOL value_is_finite(const struct value *value)
{
    UINT i;

    for (i = 0; i < value_components[value->type]; ++i)
        if (!isfinite(value->v[i]))
            return FALSE;
    return TRUE;
}

/* An expression without a finite result leaves the last value, as Microsoft documents it. One that reads its own property
 * counts again only after another value it reads has changed. */
static BOOL binding_evaluate(struct binding *binding, struct object *object)
{
    struct resolution resolution = { object, binding->property, binding->first, binding->count, &binding->parameters, &binding->starting,
            !binding->evaluated || binding->feedback ? binding : NULL };
    const struct property *property = binding->property;
    FLOAT previous[16], cells[16];
    struct value value;

    if (!expression_evaluate(binding->expression, resolve_name, &resolution, &value) || !value_fits(&value, property->type, binding->count))
        return FALSE;
    binding->feedback = resolution.feedback;
    if (binding->evaluated && resolution.feedback && !resolution.changed)
        return TRUE;
    binding->evaluated = TRUE;
    if (!value_is_finite(&value))
        return TRUE;
    property_read(object, property, previous);
    memcpy(cells, previous, sizeof(cells));
    memcpy(&cells[binding->first], value.v, binding->count * sizeof(*cells));
    if (memcmp(cells, previous, value_components[property->type] * sizeof(*cells)))
        property_write(object, property, cells);
    return TRUE;
}

/* Brings a binding up to date once in every pass; one that depends on itself sees its last value. */
static void binding_update(struct binding *binding)
{
    if (binding->pass == binding->compositor->pass)
        return;
    binding->pass = binding->compositor->pass;
    if (!binding_evaluate(binding, binding->object))
        WARN("the expression of %s lost its operands.\n", debugstr_w(binding->property->name));
}

/* Writes the value of an animation that DirectComposition does not run itself. */
static void run_update(struct run *run)
{
    struct resolution resolution = { run->object, run->property, run->first, run->count, &run->parameters, &run->starting };
    const INT64 now = current_ticks();
    struct value value;
    UINT i;

    for (i = 0; run->live && i < run->key_count; ++i)
    {
        struct key *key = &run->keys[i];

        if (key->expression && expression_evaluate(key->expression, resolve_name, &resolution, &value) &&
                value_fits(&value, run->property->type, run->count) && value_is_finite(&value))
            memcpy(key->value, value.v, run->count * sizeof(*value.v));
    }
    run_store(run, AnimationStopBehavior_LeaveCurrentValue);
    if (!run->iterations || now < run->start + run->delay + run_length(run))
        run->compositor->animated = TRUE;
}

/* Called with the compositor locked. */
static void compositor_update_bindings(struct compositor *compositor)
{
    struct binding *binding;
    struct run *run;

    ++compositor->pass;
    compositor->animated = FALSE;
    LIST_FOR_EACH_ENTRY(run, &compositor->driven, struct run, drive_entry)
        run_update(run);
    LIST_FOR_EACH_ENTRY(binding, &compositor->bindings, struct binding, compositor_entry)
        binding_update(binding);
}

static HRESULT object_start_expression(struct object *object, const struct property *property, UINT first, UINT count,
        struct animation *animation)
{
    struct compositor *compositor = object->compositor;
    const WCHAR *text;
    struct binding *binding;
    UINT32 length;
    HRESULT hr;

    if (!(binding = calloc(1, sizeof(*binding))))
        return E_OUTOFMEMORY;
    binding->compositor = compositor;
    binding->property = property;
    binding->first = first;
    binding->count = count;
    list_init(&binding->parameters);

    compositor_lock(compositor);
    text = WindowsGetStringRawBuffer(animation->expression, &length);
    if (SUCCEEDED(hr = expression_create(text, length, &binding->expression)) &&
            !parameters_copy(&binding->parameters, &animation->parameters))
        hr = E_OUTOFMEMORY;
    if (SUCCEEDED(hr))
    {
        ++compositor->pass;
        object_get_value(object, property, &binding->starting);
        value_take(&binding->starting, first, count);
        if (!object_keep_value(object, property))
            hr = E_OUTOFMEMORY;
        else if (!binding_evaluate(binding, object))
            hr = E_INVALIDARG;
    }
    if (FAILED(hr))
    {
        WARN("%s takes no expression %s, hr %#lx.\n", debugstr_w(property->name), debugstr_hstring(animation->expression), hr);
        list_add_tail(&compositor->garbage, &binding->compositor_entry);
        compositor_unlock(compositor);
        return hr;
    }
    object_end_animations(object, property->type == VALUE_COLOR ? property_field(object, property) :
            (FLOAT *)property_field(object, property) + first, property->type == VALUE_COLOR ? sizeof(Color) : count * sizeof(FLOAT));
    binding->object = object;
    binding->pass = compositor->pass;
    list_add_tail(&object->bindings, &binding->entry);
    list_add_tail(&compositor->bindings, &binding->compositor_entry);
    compositor_unlock_changed(compositor);
    return S_OK;
}

static BOOL batch_takes(const struct batch *batch, BOOL endless)
{
    if (batch->ended || batch->suspended || (!batch->is_commit && batch->thread != GetCurrentThreadId()))
        return FALSE;
    return !!(batch->types & (endless ? CompositionBatchTypes_InfiniteAnimation : CompositionBatchTypes_Animation));
}

/* Called with the compositor locked. */
static HRESULT run_join(struct run *run, struct batch *batch)
{
    struct batch **batches;

    if (!(batches = realloc(run->batches, (run->batch_count + 1) * sizeof(*batches))))
        return E_OUTOFMEMORY;
    run->batches = batches;
    batches[run->batch_count++] = batch;
    ++batch->running;
    return S_OK;
}

static HRESULT object_start_animation(struct object *object, HSTRING name, ICompositionAnimation *iface)
{
    struct compositor *compositor = object->compositor;
    const struct property *property;
    struct animation *animation;
    struct value starting, value;
    struct binding *binding, *next_binding;
    UINT first, count, i, extra;
    struct batch *batch;
    struct run *run, *other, *next;
    BOOL live = FALSE;
    HRESULT hr = S_OK;

    TRACE("object %p, name %s, animation %p.\n", object, debugstr_hstring(name), iface);

    if (!iface || iface->lpVtbl != &animation_vtbl)
        return E_INVALIDARG;
    animation = impl_from_ICompositionAnimation(iface);
    if (animation->object.compositor != compositor)
        return E_INVALIDARG;
    if (!(property = object_find_property(&object, name, &first, &count)))
    {
        WARN("%s has no property %s.\n", debugstr_w(object->class->name), debugstr_hstring(name));
        return E_INVALIDARG;
    }
    if (!animation->is_expression && (value_components[animation->type] != count ||
            (animation->type == VALUE_COLOR) != (property->type == VALUE_COLOR) ||
            (animation->type == VALUE_BOOLEAN) != (property->type == VALUE_BOOLEAN)))
        return E_INVALIDARG;
    if (property->flags & PROPERTY_MISSING)
    {
        FIXME("the property %s stays unanimated.\n", debugstr_w(property->name));
        return E_NOTIMPL;
    }
    if (animation->is_expression)
        return object_start_expression(object, property, first, count, animation);

    compositor_lock(compositor);
    if (!animation->key_count)
    {
        LIST_FOR_EACH_ENTRY_SAFE(other, next, &object->runs, struct run, entry)
            if (other->property == property && other->first < first + count && first < other->first + other->count)
                run_store(other, AnimationStopBehavior_LeaveCurrentValue);
        object_end_animations(object, property->type == VALUE_COLOR ? property_field(object, property) :
                (FLOAT *)property_field(object, property) + first, property->type == VALUE_COLOR ? sizeof(Color) : count * sizeof(FLOAT));
        compositor_unlock_changed(compositor);
        return S_OK;
    }
    extra = animation->keys[0].progress > 0.0f;
    if (!(run = calloc(1, FIELD_OFFSET(struct run, keys[animation->key_count + extra]))))
    {
        compositor_unlock(compositor);
        return E_OUTOFMEMORY;
    }
    ++compositor->pass;
    object_get_value(object, property, &starting);
    value_take(&starting, first, count);
    memcpy(run->initial, starting.v, count * sizeof(*starting.v));
    /* FIXME: an animation without a frame at 0 starts from the current value; Microsoft does not document that case */
    memcpy(run->keys[0].value, run->initial, sizeof(run->initial));
    memcpy(&run->keys[extra], animation->keys, animation->key_count * sizeof(*animation->keys));
    run->key_count = animation->key_count + extra;
    for (i = 0; i < run->key_count; ++i)
    {
        struct resolution resolution = { object, property, first, count, &animation->parameters, &starting };
        struct key *key = &run->keys[i];

        if (key->expression)
        {
            if (!expression_evaluate(key->expression, resolve_name, &resolution, &value) || !value_fits(&value, property->type, count) ||
                    !value_is_finite(&value))
            {
                free(run);
                compositor_unlock(compositor);
                return E_INVALIDARG;
            }
            memcpy(key->value, value.v, count * sizeof(*value.v));
            if (resolution.inputs || resolution.feedback)
                live = TRUE;
        }
        TRACE("key %.8e: {%.8e, %.8e, %.8e, %.8e}.\n", key->progress, key->value[0], key->value[1], key->value[2], key->value[3]);
    }
    list_init(&run->parameters);
    list_init(&run->drive_entry);
    if (!object_keep_value(object, property) || (live && !parameters_copy(&run->parameters, &animation->parameters)) ||
            !(run->timer = CreateThreadpoolTimer(run_timer, run, NULL)))
    {
        compositor_unlock(compositor);
        parameters_free(&run->parameters);
        free(run);
        return E_OUTOFMEMORY;
    }
    for (i = 0; i < run->key_count; ++i)
    {
        if (live && run->keys[i].expression)
            expression_addref(run->keys[i].expression);
        else
            run->keys[i].expression = NULL;
    }
    run->live = live;
    run->driven = live || (property->flags & PROPERTY_FRAME_BY_FRAME);
    run->starting = starting;
    run->ref = 1;
    run->compositor = compositor;
    ICompositor_AddRef(&compositor->ICompositor_iface);
    run->property = property;
    run->first = first;
    run->count = count;
    run->serial = ++compositor->next_serial;
    run->delay = animation->delay.Duration;
    run->duration = animation->duration.Duration;
    run->iterations = animation->iteration == AnimationIterationBehavior_Forever ? 0 : animation->iteration_count;
    run->stop = animation->stop;

    LIST_FOR_EACH_ENTRY(batch, &compositor->batches, struct batch, entry)
    {
        if (!batch_takes(batch, !run->iterations))
            continue;
        if (InterlockedIncrement(&batch->object.ref) == 1)
        {
            InterlockedDecrement(&batch->object.ref);
            continue;
        }
        if (FAILED(hr = run_join(run, batch)))
        {
            InterlockedDecrement(&batch->object.ref);
            break;
        }
    }
    if (FAILED(hr))
    {
        list_init(&run->entry);
        list_init(&run->commit_entry);
        run_disconnect(run);
        compositor_unlock(compositor);
        return hr;
    }

    LIST_FOR_EACH_ENTRY_SAFE(other, next, &object->runs, struct run, entry)
    {
        if (other->property != property || other->first >= first + count || first >= other->first + other->count)
            continue;
        run_store(other, AnimationStopBehavior_LeaveCurrentValue);
        run_disconnect(other);
    }
    LIST_FOR_EACH_ENTRY_SAFE(binding, next_binding, &object->bindings, struct binding, entry)
        if (binding->property == property && binding->first < first + count && first < binding->first + binding->count)
            binding_disconnect(binding);
    run->object = object;
    list_add_tail(&object->runs, &run->entry);
    list_add_tail(&compositor->runs, &run->commit_entry);
    compositor_unlock_changed(compositor);
    return S_OK;
}

static HRESULT object_stop_animation(struct object *object, HSTRING name)
{
    struct compositor *compositor = object->compositor;
    const struct property *property;
    struct binding *binding, *next_binding;
    struct run *run, *next;
    BOOL changed = FALSE;
    UINT first, count;

    TRACE("object %p, name %s.\n", object, debugstr_hstring(name));

    if (!(property = object_find_property(&object, name, &first, &count)))
        return E_INVALIDARG;
    compositor_lock(compositor);
    LIST_FOR_EACH_ENTRY_SAFE(binding, next_binding, &object->bindings, struct binding, entry)
        if (binding->property == property && binding->first < first + count && first < binding->first + binding->count)
            binding_disconnect(binding);
    LIST_FOR_EACH_ENTRY_SAFE(run, next, &object->runs, struct run, entry)
    {
        if (run->property != property || run->first >= first + count || first >= run->first + run->count)
            continue;
        run_store(run, run->stop);
        run_disconnect(run);
        changed = TRUE;
    }
    if (changed)
        compositor_unlock_changed(compositor);
    else
        compositor_unlock(compositor);
    return S_OK;
}

/* What a commit published: its animations start and its batches settle once DWM has consumed it. */
struct settlement
{
    struct compositor *compositor;
    UINT run_count;
    UINT batch_count;
    struct run **runs;
    struct batch **batches;
};

static void settlement_free(struct settlement *settlement)
{
    if (!settlement)
        return;
    free(settlement->runs);
    free(settlement->batches);
    free(settlement);
}

/* Called with the compositor locked. */
static HRESULT settlement_create(struct compositor *compositor, struct settlement **out)
{
    struct settlement *settlement;
    struct batch *batch;
    UINT runs = list_count(&compositor->runs), batches = 0;

    *out = NULL;
    LIST_FOR_EACH_ENTRY(batch, &compositor->batches, struct batch, entry)
        batches += batch->ended || batch->is_commit;
    if (!runs && !batches)
        return S_OK;
    if (!(settlement = calloc(1, sizeof(*settlement))) ||
            (runs && !(settlement->runs = calloc(runs, sizeof(*settlement->runs)))) ||
            (batches && !(settlement->batches = calloc(batches, sizeof(*settlement->batches)))))
    {
        settlement_free(settlement);
        return E_OUTOFMEMORY;
    }
    settlement->compositor = compositor;
    *out = settlement;
    return S_OK;
}

static void CALLBACK settlement_finish(PTP_CALLBACK_INSTANCE instance, void *context)
{
    struct settlement *settlement = context;
    struct compositor *compositor = settlement->compositor;
    IDCompositionDesktopDevice *device = compositor->device;
    UINT i;

    device->lpVtbl->WaitForCommitCompletion(device);

    compositor_lock(compositor);
    for (i = 0; i < settlement->run_count; ++i)
    {
        struct run *run = settlement->runs[i];
        ULARGE_INTEGER due;
        FILETIME time;

        if (!run->object || run->finishing || !run->iterations)
            continue;
        due.QuadPart = (ULONGLONG)-(run->delay + run_length(run));
        time.dwLowDateTime = due.LowPart;
        time.dwHighDateTime = due.HighPart;
        run_arm(run, &time);
    }
    for (i = 0; i < settlement->batch_count; ++i)
        settlement->batches[i]->settled = TRUE;
    compositor_unlock(compositor);

    for (i = 0; i < settlement->run_count; ++i)
        run_release(settlement->runs[i]);
    for (i = 0; i < settlement->batch_count; ++i)
    {
        struct batch *batch = settlement->batches[i];
        BOOL ready;

        compositor_lock(compositor);
        ready = batch_ready(batch);
        compositor_unlock(compositor);
        if (ready)
            batch_raise(batch);
        object_Release(&batch->object);
    }
    settlement_free(settlement);
    compositor_release(compositor);
}

/* Called with the compositor locked, before the tree is arranged. */
static void settlement_take(struct settlement *settlement)
{
    struct compositor *compositor = settlement->compositor;
    const INT64 now = current_ticks();
    struct batch *batch, *next_batch;
    struct run *run, *next;

    LIST_FOR_EACH_ENTRY_SAFE(run, next, &compositor->runs, struct run, commit_entry)
    {
        list_remove(&run->commit_entry);
        list_init(&run->commit_entry);
        InterlockedIncrement(&run->ref);
        run->committed = TRUE;
        run->start = now;
        settlement->runs[settlement->run_count++] = run;
        if (run->driven)
            list_add_tail(&compositor->driven, &run->drive_entry);
    }
    LIST_FOR_EACH_ENTRY_SAFE(batch, next_batch, &compositor->batches, struct batch, entry)
    {
        if (!batch->ended && !batch->is_commit)
            continue;
        batch->ended = TRUE;
        list_remove(&batch->entry);
        list_init(&batch->entry);
        settlement->batches[settlement->batch_count++] = batch;
    }
}

/* ==================== Property sets ==================== */

struct property_entry
{
    struct list entry;
    struct property property;
    union
    {
        FLOAT cells[16];
        Color color;
    } data;
    WCHAR name[1];
};

static HRESULT property_set_insert(struct property_set *set, HSTRING name, const struct value *value)
{
    struct compositor *compositor = set->object.compositor;
    struct object *object = &set->object;
    const struct property *property;
    struct property_entry *entry;
    const WCHAR *text;
    UINT32 length;

    TRACE("set %p, name %s, type %u.\n", set, debugstr_hstring(name), value->type);

    text = WindowsGetStringRawBuffer(name, &length);
    if (!length)
        return E_INVALIDARG;
    compositor_lock(compositor);
    if ((property = property_set_find(&object, text, length)))
    {
        entry = CONTAINING_RECORD(property, struct property_entry, property);
        object_disconnect(object, &entry->data, sizeof(entry->data));
    }
    else
    {
        if (!(entry = calloc(1, FIELD_OFFSET(struct property_entry, name[length + 1]))))
        {
            compositor_unlock(compositor);
            return E_OUTOFMEMORY;
        }
        memcpy(entry->name, text, length * sizeof(*text));
        entry->property.name = entry->name;
        entry->property.data = &entry->data;
        list_add_tail(&set->entries, &entry->entry);
    }
    entry->property.type = value->type;
    property_write(object, &entry->property, value->v);
    compositor_unlock_changed(compositor);
    return S_OK;
}

static HRESULT property_set_get(struct property_set *set, HSTRING name, enum value_type type, FLOAT *cells, CompositionGetValueStatus *result)
{
    struct object *object = &set->object;
    const struct property *property;
    struct shadow *shadow;
    const WCHAR *text;
    UINT32 length;

    TRACE("set %p, name %s, type %u, result %p.\n", set, debugstr_hstring(name), type, result);

    memset(cells, 0, 16 * sizeof(*cells));
    if (!result)
        return E_POINTER;
    text = WindowsGetStringRawBuffer(name, &length);
    compositor_lock(set->object.compositor);
    if (!(property = property_set_find(&object, text, length)))
        *result = CompositionGetValueStatus_NotFound;
    else if (property->type != type)
        *result = CompositionGetValueStatus_TypeMismatch;
    else
    {
        shadow = shadow_find(object, property_field(object, property));
        property_load(shadow ? shadow->data : property_field(object, property), type, cells);
        *result = CompositionGetValueStatus_Succeeded;
    }
    compositor_unlock(set->object.compositor);
    return S_OK;
}

#define DEFINE_SET_VALUE(pfx, iface_type, name, type, kind, back, ...) \
    static HRESULT WINAPI pfx##_Insert##name(iface_type *iface, HSTRING key, type value) \
    { \
        const struct value converted = { kind, { __VA_ARGS__ } }; \
        return property_set_insert(impl_from_##iface_type(iface), key, &converted); \
    } \
    static HRESULT WINAPI pfx##_TryGet##name(iface_type *iface, HSTRING key, type *value, CompositionGetValueStatus *result) \
    { \
        FLOAT cells[16]; \
        HRESULT hr; \
        if (!value) \
            return E_POINTER; \
        if (SUCCEEDED(hr = property_set_get(impl_from_##iface_type(iface), key, kind, cells, result))) \
            back; \
        return hr; \
    }

#define COPY_CELLS memcpy(value, cells, sizeof(*value))

DEFINE_IINSPECTABLE(property_set, ICompositionPropertySet, struct property_set)
DEFINE_SET_VALUE(property_set, ICompositionPropertySet, Color, Color, VALUE_COLOR,
        *value = ((Color){ (BYTE)cells[0], (BYTE)cells[1], (BYTE)cells[2], (BYTE)cells[3] }), value.A, value.R, value.G, value.B)
DEFINE_SET_VALUE(property_set, ICompositionPropertySet, Matrix3x2, Matrix3x2, VALUE_MATRIX3X2, COPY_CELLS, MATRIX3X2_CELLS(value))
DEFINE_SET_VALUE(property_set, ICompositionPropertySet, Matrix4x4, Matrix4x4, VALUE_MATRIX4X4, COPY_CELLS, MATRIX4X4_CELLS(value))
DEFINE_SET_VALUE(property_set, ICompositionPropertySet, Quaternion, Quaternion, VALUE_QUATERNION, COPY_CELLS,
        value.X, value.Y, value.Z, value.W)
DEFINE_SET_VALUE(property_set, ICompositionPropertySet, Scalar, FLOAT, VALUE_SCALAR, COPY_CELLS, value)
DEFINE_SET_VALUE(property_set, ICompositionPropertySet, Vector2, Vector2, VALUE_VECTOR2, COPY_CELLS, value.X, value.Y)
DEFINE_SET_VALUE(property_set, ICompositionPropertySet, Vector3, Vector3, VALUE_VECTOR3, COPY_CELLS, value.X, value.Y, value.Z)
DEFINE_SET_VALUE(property_set, ICompositionPropertySet, Vector4, Vector4, VALUE_VECTOR4, COPY_CELLS, value.X, value.Y, value.Z, value.W)

static const ICompositionPropertySetVtbl property_set_vtbl =
{
    IINSPECTABLE_ENTRIES(property_set),
    property_set_InsertColor,
    property_set_InsertMatrix3x2,
    property_set_InsertMatrix4x4,
    property_set_InsertQuaternion,
    property_set_InsertScalar,
    property_set_InsertVector2,
    property_set_InsertVector3,
    property_set_InsertVector4,
    property_set_TryGetColor,
    property_set_TryGetMatrix3x2,
    property_set_TryGetMatrix4x4,
    property_set_TryGetQuaternion,
    property_set_TryGetScalar,
    property_set_TryGetVector2,
    property_set_TryGetVector3,
    property_set_TryGetVector4,
};

DEFINE_IINSPECTABLE(property_set2, ICompositionPropertySet2, struct property_set)
DEFINE_SET_VALUE(property_set2, ICompositionPropertySet2, Boolean, boolean, VALUE_BOOLEAN, *value = cells[0] != 0.0f, value ? 1.0f : 0.0f)

static const ICompositionPropertySet2Vtbl property_set2_vtbl =
{
    IINSPECTABLE_ENTRIES(property_set2),
    property_set2_InsertBoolean,
    property_set2_TryGetBoolean,
};

static void *property_set_query(struct object *object, REFIID iid)
{
    struct property_set *set = (struct property_set *)object;

    if (!iid || IsEqualGUID(iid, &IID_ICompositionPropertySet))
        return &set->ICompositionPropertySet_iface;
    if (IsEqualGUID(iid, &IID_ICompositionPropertySet2))
        return &set->ICompositionPropertySet2_iface;
    return NULL;
}

static void property_set_destroy(struct object *object)
{
    struct property_set *set = (struct property_set *)object;
    struct property_entry *entry, *next;

    LIST_FOR_EACH_ENTRY_SAFE(entry, next, &set->entries, struct property_entry, entry)
        free(entry);
}

static const struct class_info property_set_class =
    { RuntimeClass_Windows_UI_Composition_CompositionPropertySet, property_set_query, property_set_destroy };

static struct property_set *property_set_create(struct compositor *compositor, struct object *outer)
{
    struct property_set *set;

    if (!(set = calloc(1, sizeof(*set))))
        return NULL;
    if (outer)
        object_init_inner(&set->object, &property_set_class, outer);
    else
        object_init(&set->object, &property_set_class, compositor);
    set->ICompositionPropertySet_iface.lpVtbl = &property_set_vtbl;
    set->ICompositionPropertySet2_iface.lpVtbl = &property_set2_vtbl;
    list_init(&set->entries);
    return set;
}

static const struct property *property_set_find(struct object **object, const WCHAR *name, UINT length)
{
    struct property_set *set = (*object)->class == &property_set_class ? (struct property_set *)*object : (*object)->properties;
    struct property_entry *entry;

    if (!set)
        return NULL;
    LIST_FOR_EACH_ENTRY(entry, &set->entries, struct property_entry, entry)
    {
        if (wcslen(entry->name) != length || _wcsnicmp(entry->name, name, length))
            continue;
        *object = &set->object;
        return &entry->property;
    }
    return NULL;
}

static HRESULT object_get_properties(struct object *object, ICompositionPropertySet **value)
{
    struct property_set *set;

    if (!value)
        return E_POINTER;
    object = object_get_root(object);
    compositor_lock(object->compositor);
    if (object->class == &property_set_class)
        set = (struct property_set *)object;
    else if (!(set = object->properties))
        set = object->properties = property_set_create(object->compositor, object);
    compositor_unlock(object->compositor);
    if (!(*value = set ? &set->ICompositionPropertySet_iface : NULL))
        return E_OUTOFMEMORY;
    ICompositionPropertySet_AddRef(*value);
    return S_OK;
}

static void object_free_properties(struct object *object)
{
    if (!object->properties)
        return;
    object_free_shadows(&object->properties->object);
    property_set_destroy(&object->properties->object);
    free(object->properties);
}

/* ==================== Clips ==================== */

struct clip
{
    struct object object;
    ICompositionClip ICompositionClip_iface;
    IInsetClip IInsetClip_iface;
    struct insets insets;
};

DEFINE_IINSPECTABLE(clip, ICompositionClip, struct clip)

static const ICompositionClipVtbl clip_vtbl = { IINSPECTABLE_ENTRIES(clip) };

DEFINE_IINSPECTABLE(inset_clip, IInsetClip, struct clip)
DEFINE_PROPERTY(inset_clip, IInsetClip, BottomInset, FLOAT, insets.bottom, object.compositor)
DEFINE_PROPERTY(inset_clip, IInsetClip, LeftInset, FLOAT, insets.left, object.compositor)
DEFINE_PROPERTY(inset_clip, IInsetClip, RightInset, FLOAT, insets.right, object.compositor)
DEFINE_PROPERTY(inset_clip, IInsetClip, TopInset, FLOAT, insets.top, object.compositor)

static const IInsetClipVtbl inset_clip_vtbl =
{
    IINSPECTABLE_ENTRIES(inset_clip),
    inset_clip_get_BottomInset,
    inset_clip_put_BottomInset,
    inset_clip_get_LeftInset,
    inset_clip_put_LeftInset,
    inset_clip_get_RightInset,
    inset_clip_put_RightInset,
    inset_clip_get_TopInset,
    inset_clip_put_TopInset,
};

static void *clip_query(struct object *object, REFIID iid)
{
    struct clip *clip = (struct clip *)object;

    if (!iid || IsEqualGUID(iid, &IID_IInsetClip))
        return &clip->IInsetClip_iface;
    if (IsEqualGUID(iid, &IID_ICompositionClip))
        return &clip->ICompositionClip_iface;
    return NULL;
}

static const struct property clip_properties[] =
{
    { L"LeftInset", VALUE_SCALAR, offsetof(struct clip, insets.left) },
    { L"TopInset", VALUE_SCALAR, offsetof(struct clip, insets.top) },
    { L"RightInset", VALUE_SCALAR, offsetof(struct clip, insets.right) },
    { L"BottomInset", VALUE_SCALAR, offsetof(struct clip, insets.bottom) },
    { NULL }
};

static const struct class_info clip_class =
{
    RuntimeClass_Windows_UI_Composition_InsetClip, clip_query, object_destroy_nothing, FALSE, clip_properties
};

/* ==================== Visuals ==================== */

enum channel
{
    CHANNEL_OFFSET_X,
    CHANNEL_OFFSET_Y,
    CHANNEL_OPACITY,
    CHANNEL_VISIBILITY,
    CHANNEL_SCALE_X,
    CHANNEL_SCALE_Y,
    CHANNEL_CLIP_LEFT,
    CHANNEL_CLIP_TOP,
    CHANNEL_CLIP_RIGHT,
    CHANNEL_CLIP_BOTTOM,
    CHANNEL_COUNT
};

struct piece
{
    IDCompositionVisual *outer;
    IDCompositionVisual *inner;
    BOOL attached;
};

struct visual
{
    struct object object;
    IVisual IVisual_iface;
    IVisual2 IVisual2_iface;
    IContainerVisual IContainerVisual_iface;
    ISpriteVisual ISpriteVisual_iface;
    BOOL is_sprite;

    struct
    {
        struct object object;
        IVisualCollection IVisualCollection_iface;
        struct visual *owner;
    } collection;

    struct visual *parent;
    struct list entry;
    struct list children;
    INT32 child_count;
    void *target;

    Vector2 anchor;
    Vector3 center;
    Vector3 offset;
    Vector3 scale;
    Vector2 size;
    Vector3 relative_offset;
    Vector2 relative_size;
    FLOAT opacity;
    FLOAT visibility;
    Matrix4x4 matrix;
    CompositionBackfaceVisibility backface_visibility;
    CompositionCompositeMode composite_mode;
    CompositionCompositeMode drawn_mode;
    struct clip *clip;
    struct brush *brush;

    IDCompositionVisual *node;
    IDCompositionMatrixTransform *transform;
    IDCompositionRectangleClip *node_clip;
    IDCompositionEffectGroup *effect;
    IDCompositionMatrixTransform3D *effect_matrix;
    UINT64 bound[CHANNEL_COUNT];
    FLOAT placed[CHANNEL_COUNT];
    struct piece pieces[9];
};

static const IVisualVtbl visual_vtbl;

DEFINE_IINSPECTABLE(visual, IVisual, struct visual)
DEFINE_PROPERTY(visual, IVisual, AnchorPoint, Vector2, anchor, object.compositor)
/* No visual can be turned around yet, so its back never shows */
DEFINE_PROPERTY(visual, IVisual, BackfaceVisibility, CompositionBackfaceVisibility, backface_visibility, object.compositor)
DEFINE_FIXED_PROPERTY(visual, IVisual, BorderMode, CompositionBorderMode, CompositionBorderMode_Inherit,
        value == CompositionBorderMode_Inherit)
DEFINE_PROPERTY(visual, IVisual, CenterPoint, Vector3, center, object.compositor)
DEFINE_GET(visual, IVisual, CompositeMode, CompositionCompositeMode, composite_mode)
DEFINE_PROPERTY(visual, IVisual, Offset, Vector3, offset, object.compositor)
DEFINE_PROPERTY(visual, IVisual, Opacity, FLOAT, opacity, object.compositor)
DEFINE_FIXED_PROPERTY(visual, IVisual, Orientation, Quaternion, ((Quaternion){ 0.0f, 0.0f, 0.0f, 1.0f }),
        !value.X && !value.Y && !value.Z && value.W == 1.0f)
DEFINE_FIXED_PROPERTY(visual, IVisual, RotationAngle, FLOAT, 0.0f, !value)
DEFINE_FIXED_PROPERTY(visual, IVisual, RotationAngleInDegrees, FLOAT, 0.0f, !value)
DEFINE_FIXED_PROPERTY(visual, IVisual, RotationAxis, Vector3, ((Vector3){ 0.0f, 0.0f, 1.0f }), !value.X && !value.Y && value.Z == 1.0f)
DEFINE_PROPERTY(visual, IVisual, Scale, Vector3, scale, object.compositor)
DEFINE_PROPERTY(visual, IVisual, Size, Vector2, size, object.compositor)

static HRESULT WINAPI visual_get_IsVisible(IVisual *iface, boolean *value)
{
    struct visual *visual;
    FLOAT visibility;

    if (!value)
        return E_POINTER;
    visual = impl_from_IVisual(iface);
    object_read(&visual->object, &visual->visibility, &visibility, sizeof(visibility));
    *value = visibility != 0.0f;
    return S_OK;
}

static HRESULT WINAPI visual_put_IsVisible(IVisual *iface, boolean value)
{
    struct visual *visual = impl_from_IVisual(iface);

    compositor_lock(visual->object.compositor);
    object_disconnect(&visual->object, &visual->visibility, sizeof(visual->visibility));
    visual->visibility = value ? 1.0f : 0.0f;
    compositor_unlock_changed(visual->object.compositor);
    return S_OK;
}

static HRESULT WINAPI visual_put_CompositeMode(IVisual *iface, CompositionCompositeMode value)
{
    struct visual *visual = impl_from_IVisual(iface);

    TRACE("iface %p, value %d.\n", iface, value);

    if ((UINT)value > CompositionCompositeMode_MinBlend)
        return E_INVALIDARG;
    if (value == CompositionCompositeMode_MinBlend)
        FIXME("DWM draws the minimum blend like the source over blend.\n");
    compositor_lock(visual->object.compositor);
    visual->composite_mode = value;
    compositor_unlock_changed(visual->object.compositor);
    return S_OK;
}

static HRESULT WINAPI visual_get_Clip(IVisual *iface, ICompositionClip **value)
{
    struct visual *visual = impl_from_IVisual(iface);

    if (!value)
        return E_POINTER;
    compositor_lock(visual->object.compositor);
    if ((*value = visual->clip ? &visual->clip->ICompositionClip_iface : NULL))
        ICompositionClip_AddRef(*value);
    compositor_unlock(visual->object.compositor);
    return S_OK;
}

static HRESULT WINAPI visual_put_Clip(IVisual *iface, ICompositionClip *value)
{
    struct visual *visual = impl_from_IVisual(iface);
    struct clip *previous;

    TRACE("iface %p, value %p.\n", iface, value);

    if (value && (value->lpVtbl != &clip_vtbl || impl_from_ICompositionClip(value)->object.compositor != visual->object.compositor))
        return E_INVALIDARG;
    if (value)
        ICompositionClip_AddRef(value);
    compositor_lock(visual->object.compositor);
    previous = visual->clip;
    visual->clip = value ? impl_from_ICompositionClip(value) : NULL;
    compositor_unlock_changed(visual->object.compositor);
    if (previous)
        object_Release(&previous->object);
    return S_OK;
}

static HRESULT WINAPI visual_get_Parent(IVisual *iface, IContainerVisual **value)
{
    struct visual *visual = impl_from_IVisual(iface);

    if (!value)
        return E_POINTER;
    compositor_lock(visual->object.compositor);
    if ((*value = visual->parent ? &visual->parent->IContainerVisual_iface : NULL))
        IContainerVisual_AddRef(*value);
    compositor_unlock(visual->object.compositor);
    return S_OK;
}

static const Matrix4x4 identity_matrix =
{
    1.0f, 0.0f, 0.0f, 0.0f,
    0.0f, 1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f,
    0.0f, 0.0f, 0.0f, 1.0f
};

static HRESULT WINAPI visual_get_TransformMatrix(IVisual *iface, Matrix4x4 *value)
{
    if (!value)
        return E_POINTER;
    object_read(&impl_from_IVisual(iface)->object, &impl_from_IVisual(iface)->matrix, value, sizeof(*value));
    return S_OK;
}

static HRESULT WINAPI visual_put_TransformMatrix(IVisual *iface, Matrix4x4 value)
{
    struct visual *visual = impl_from_IVisual(iface);
    const FLOAT *cells = &value.M11;
    UINT i;

    TRACE("iface %p, value {%.8e %.8e %.8e %.8e} {%.8e %.8e %.8e %.8e} {%.8e %.8e %.8e %.8e} {%.8e %.8e %.8e %.8e}.\n", iface,
            value.M11, value.M12, value.M13, value.M14, value.M21, value.M22, value.M23, value.M24,
            value.M31, value.M32, value.M33, value.M34, value.M41, value.M42, value.M43, value.M44);

    for (i = 0; i < sizeof(value) / sizeof(*cells); ++i)
        if (!isfinite(cells[i]))
            return E_INVALIDARG;
    compositor_lock(visual->object.compositor);
    object_disconnect(&visual->object, &visual->matrix, sizeof(visual->matrix));
    visual->matrix = value;
    compositor_unlock_changed(visual->object.compositor);
    return S_OK;
}

static const IVisualVtbl visual_vtbl =
{
    IINSPECTABLE_ENTRIES(visual),
    visual_get_AnchorPoint,
    visual_put_AnchorPoint,
    visual_get_BackfaceVisibility,
    visual_put_BackfaceVisibility,
    visual_get_BorderMode,
    visual_put_BorderMode,
    visual_get_CenterPoint,
    visual_put_CenterPoint,
    visual_get_Clip,
    visual_put_Clip,
    visual_get_CompositeMode,
    visual_put_CompositeMode,
    visual_get_IsVisible,
    visual_put_IsVisible,
    visual_get_Offset,
    visual_put_Offset,
    visual_get_Opacity,
    visual_put_Opacity,
    visual_get_Orientation,
    visual_put_Orientation,
    visual_get_Parent,
    visual_get_RotationAngle,
    visual_put_RotationAngle,
    visual_get_RotationAngleInDegrees,
    visual_put_RotationAngleInDegrees,
    visual_get_RotationAxis,
    visual_put_RotationAxis,
    visual_get_Scale,
    visual_put_Scale,
    visual_get_Size,
    visual_put_Size,
    visual_get_TransformMatrix,
    visual_put_TransformMatrix,
};

DEFINE_IINSPECTABLE(visual2, IVisual2, struct visual)
DEFINE_FIXED_PROPERTY(visual2, IVisual2, ParentForTransform, IVisual *, NULL, !value)
DEFINE_PROPERTY(visual2, IVisual2, RelativeOffsetAdjustment, Vector3, relative_offset, object.compositor)
DEFINE_PROPERTY(visual2, IVisual2, RelativeSizeAdjustment, Vector2, relative_size, object.compositor)

static const IVisual2Vtbl visual2_vtbl =
{
    IINSPECTABLE_ENTRIES(visual2),
    visual2_get_ParentForTransform,
    visual2_put_ParentForTransform,
    visual2_get_RelativeOffsetAdjustment,
    visual2_put_RelativeOffsetAdjustment,
    visual2_get_RelativeSizeAdjustment,
    visual2_put_RelativeSizeAdjustment,
};

DEFINE_IINSPECTABLE(container, IContainerVisual, struct visual)

static HRESULT WINAPI container_get_Children(IContainerVisual *iface, IVisualCollection **value)
{
    struct visual *visual = impl_from_IContainerVisual(iface);

    if (!value)
        return E_POINTER;
    *value = &visual->collection.IVisualCollection_iface;
    IVisualCollection_AddRef(*value);
    return S_OK;
}

static const IContainerVisualVtbl container_vtbl =
{
    IINSPECTABLE_ENTRIES(container),
    container_get_Children,
};

DEFINE_IINSPECTABLE(sprite, ISpriteVisual, struct visual)

static HRESULT WINAPI sprite_get_Brush(ISpriteVisual *iface, ICompositionBrush **value)
{
    struct visual *visual = impl_from_ISpriteVisual(iface);
    return get_brush(visual->object.compositor, &visual->brush, value);
}

static HRESULT WINAPI sprite_put_Brush(ISpriteVisual *iface, ICompositionBrush *value)
{
    struct visual *visual = impl_from_ISpriteVisual(iface);
    TRACE("iface %p, value %p.\n", iface, value);
    return put_brush(visual->object.compositor, &visual->brush, value, TRUE);
}

static const ISpriteVisualVtbl sprite_vtbl =
{
    IINSPECTABLE_ENTRIES(sprite),
    sprite_get_Brush,
    sprite_put_Brush,
};

static void *visual_query(struct object *object, REFIID iid)
{
    struct visual *visual = (struct visual *)object;

    if (!iid)
        return visual->is_sprite ? (void *)&visual->ISpriteVisual_iface : (void *)&visual->IContainerVisual_iface;
    if (IsEqualGUID(iid, &IID_IVisual))
        return &visual->IVisual_iface;
    if (IsEqualGUID(iid, &IID_IVisual2))
        return &visual->IVisual2_iface;
    if (IsEqualGUID(iid, &IID_IContainerVisual))
        return &visual->IContainerVisual_iface;
    if (visual->is_sprite && IsEqualGUID(iid, &IID_ISpriteVisual))
        return &visual->ISpriteVisual_iface;
    return NULL;
}

static void visual_detach(struct visual *child)
{
    struct visual *parent = child->parent;

    parent->node->lpVtbl->RemoveVisual(parent->node, child->node);
    list_remove(&child->entry);
    parent->child_count--;
    child->parent = NULL;
}

static void visual_abandon(struct object *object)
{
    struct visual *visual = (struct visual *)object, *child, *next;
    struct brush *brush = visual->brush;
    struct clip *clip = visual->clip;

    LIST_FOR_EACH_ENTRY_SAFE(child, next, &visual->children, struct visual, entry)
    {
        visual_detach(child);
        object_Release(&child->object);
    }
    visual->brush = NULL;
    visual->clip = NULL;
    if (brush)
        object_Release(&brush->object);
    if (clip)
        object_Release(&clip->object);
}

static void visual_destroy(struct object *object)
{
    struct visual *visual = (struct visual *)object;
    UINT i;

    for (i = 0; i < ARRAY_SIZE(visual->pieces); ++i)
    {
        if (visual->pieces[i].inner)
            IUnknown_Release((IUnknown *)visual->pieces[i].inner);
        if (visual->pieces[i].outer)
            IUnknown_Release((IUnknown *)visual->pieces[i].outer);
    }
    if (visual->node)
        IUnknown_Release((IUnknown *)visual->node);
    if (visual->transform)
        IUnknown_Release((IUnknown *)visual->transform);
    if (visual->node_clip)
        IUnknown_Release((IUnknown *)visual->node_clip);
    if (visual->effect)
        IUnknown_Release((IUnknown *)visual->effect);
    if (visual->effect_matrix)
        IUnknown_Release((IUnknown *)visual->effect_matrix);
}

static const FLOAT no_rotation[] = { 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };

static const struct property visual_properties[] =
{
    { L"AnchorPoint", VALUE_VECTOR2, offsetof(struct visual, anchor), PROPERTY_FRAME_BY_FRAME },
    { L"CenterPoint", VALUE_VECTOR3, offsetof(struct visual, center), PROPERTY_FRAME_BY_FRAME },
    { L"IsVisible", VALUE_BOOLEAN, offsetof(struct visual, visibility) },
    { L"Offset", VALUE_VECTOR3, offsetof(struct visual, offset) },
    { L"Opacity", VALUE_SCALAR, offsetof(struct visual, opacity) },
    { L"Orientation", VALUE_QUATERNION, 0, PROPERTY_MISSING, (void *)&no_rotation[1] },
    { L"RelativeOffsetAdjustment", VALUE_VECTOR3, offsetof(struct visual, relative_offset), PROPERTY_FRAME_BY_FRAME },
    { L"RelativeSizeAdjustment", VALUE_VECTOR2, offsetof(struct visual, relative_size), PROPERTY_FRAME_BY_FRAME },
    { L"RotationAngle", VALUE_SCALAR, 0, PROPERTY_MISSING, (void *)&no_rotation[0] },
    { L"RotationAngleInDegrees", VALUE_SCALAR, 0, PROPERTY_MISSING, (void *)&no_rotation[0] },
    { L"RotationAxis", VALUE_VECTOR3, 0, PROPERTY_MISSING, (void *)&no_rotation[2] },
    { L"Scale", VALUE_VECTOR3, offsetof(struct visual, scale) },
    { L"Size", VALUE_VECTOR2, offsetof(struct visual, size), PROPERTY_FRAME_BY_FRAME },
    { L"TransformMatrix", VALUE_MATRIX4X4, offsetof(struct visual, matrix) },
    { NULL }
};

static const struct class_info sprite_class =
{
    RuntimeClass_Windows_UI_Composition_SpriteVisual, visual_query, visual_destroy, FALSE, visual_properties, visual_abandon
};
static const struct class_info container_class =
{
    RuntimeClass_Windows_UI_Composition_ContainerVisual, visual_query, visual_destroy, FALSE, visual_properties, visual_abandon
};

static inline struct visual *impl_from_IVisualCollection(IVisualCollection *iface)
{
    return CONTAINING_RECORD(iface, struct visual, collection.IVisualCollection_iface);
}

static HRESULT WINAPI collection_QueryInterface(IVisualCollection *iface, REFIID iid, void **out)
{
    return object_QueryInterface(&impl_from_IVisualCollection(iface)->collection.object, iid, out);
}

static ULONG WINAPI collection_AddRef(IVisualCollection *iface)
{
    return object_AddRef(&impl_from_IVisualCollection(iface)->collection.object);
}

static ULONG WINAPI collection_Release(IVisualCollection *iface)
{
    return object_Release(&impl_from_IVisualCollection(iface)->collection.object);
}

static HRESULT WINAPI collection_GetIids(IVisualCollection *iface, ULONG *count, IID **iids)
{
    return object_GetIids(&impl_from_IVisualCollection(iface)->collection.object, count, iids);
}

static HRESULT WINAPI collection_GetRuntimeClassName(IVisualCollection *iface, HSTRING *name)
{
    return object_GetRuntimeClassName(&impl_from_IVisualCollection(iface)->collection.object, name);
}

static HRESULT WINAPI collection_GetTrustLevel(IVisualCollection *iface, TrustLevel *level)
{
    return object_GetTrustLevel(&impl_from_IVisualCollection(iface)->collection.object, level);
}

DEFINE_GET(collection, IVisualCollection, Count, INT32, child_count)

static struct visual *visual_from_child(struct visual *parent, IVisual *iface)
{
    struct visual *visual;

    if (!iface || iface->lpVtbl != &visual_vtbl)
        return NULL;
    visual = impl_from_IVisual(iface);
    return visual->object.compositor == parent->object.compositor ? visual : NULL;
}

static HRESULT collection_insert(IVisualCollection *iface, IVisual *child_iface, BOOL above, BOOL has_sibling, IVisual *sibling_iface)
{
    struct visual *parent = impl_from_IVisualCollection(iface), *child, *sibling = NULL, *ancestor;
    IDCompositionVisual *reference = NULL;
    struct list *position;
    HRESULT hr = E_INVALIDARG;
    UINT i;

    TRACE("iface %p, child %p, above %d, sibling %p.\n", iface, child_iface, above, sibling_iface);

    if (!(child = visual_from_child(parent, child_iface)))
        return E_INVALIDARG;
    if (has_sibling && !(sibling = visual_from_child(parent, sibling_iface)))
        return E_INVALIDARG;

    compositor_lock(parent->object.compositor);
    for (ancestor = parent; ancestor && ancestor != child; ancestor = ancestor->parent) {}
    if (!ancestor && !child->parent && !child->target && (!sibling || sibling->parent == parent))
    {
        if (!sibling && above && !list_empty(&parent->children))
            sibling = LIST_ENTRY(list_tail(&parent->children), struct visual, entry);
        else if (!sibling && !above && !list_empty(&parent->children))
            sibling = LIST_ENTRY(list_head(&parent->children), struct visual, entry);

        if (sibling)
        {
            reference = sibling->node;
        }
        else
        {
            above = TRUE;
            for (i = 0; i < ARRAY_SIZE(parent->pieces); ++i)
                if (parent->pieces[i].attached)
                    reference = parent->pieces[i].outer;
        }
        hr = parent->node->lpVtbl->AddVisual(parent->node, child->node, above, reference);
        if (SUCCEEDED(hr))
        {
            position = sibling ? &sibling->entry : &parent->children;
            if (above)
                list_add_after(position, &child->entry);
            else
                list_add_before(position, &child->entry);
            child->parent = parent;
            parent->child_count++;
            object_AddRef(&child->object);
        }
    }
    compositor_unlock_changed(parent->object.compositor);
    return hr;
}

static HRESULT WINAPI collection_InsertAbove(IVisualCollection *iface, IVisual *child, IVisual *sibling)
{
    return collection_insert(iface, child, TRUE, TRUE, sibling);
}

static HRESULT WINAPI collection_InsertAtBottom(IVisualCollection *iface, IVisual *child)
{
    return collection_insert(iface, child, FALSE, FALSE, NULL);
}

static HRESULT WINAPI collection_InsertAtTop(IVisualCollection *iface, IVisual *child)
{
    return collection_insert(iface, child, TRUE, FALSE, NULL);
}

static HRESULT WINAPI collection_InsertBelow(IVisualCollection *iface, IVisual *child, IVisual *sibling)
{
    return collection_insert(iface, child, FALSE, TRUE, sibling);
}

static HRESULT WINAPI collection_Remove(IVisualCollection *iface, IVisual *child_iface)
{
    struct visual *parent = impl_from_IVisualCollection(iface), *child;
    BOOL found;

    TRACE("iface %p, child %p.\n", iface, child_iface);

    if (!(child = visual_from_child(parent, child_iface)))
        return E_INVALIDARG;
    compositor_lock(parent->object.compositor);
    if ((found = child->parent == parent))
        visual_detach(child);
    compositor_unlock_changed(parent->object.compositor);
    if (!found)
        return E_INVALIDARG;
    object_Release(&child->object);
    return S_OK;
}

static HRESULT WINAPI collection_RemoveAll(IVisualCollection *iface)
{
    struct visual *parent = impl_from_IVisualCollection(iface), *child, *next;

    TRACE("iface %p.\n", iface);

    compositor_lock(parent->object.compositor);
    LIST_FOR_EACH_ENTRY_SAFE(child, next, &parent->children, struct visual, entry)
    {
        visual_detach(child);
        object_Release(&child->object);
    }
    compositor_unlock_changed(parent->object.compositor);
    return S_OK;
}

static const IVisualCollectionVtbl collection_vtbl =
{
    IINSPECTABLE_ENTRIES(collection),
    collection_get_Count,
    collection_InsertAbove,
    collection_InsertAtBottom,
    collection_InsertAtTop,
    collection_InsertBelow,
    collection_Remove,
    collection_RemoveAll,
};

/* TODO: IIterable<Visual> */
static void *collection_query(struct object *object, REFIID iid)
{
    struct visual *visual = CONTAINING_RECORD(object, struct visual, collection.object);

    if (!iid || IsEqualGUID(iid, &IID_IVisualCollection))
        return &visual->collection.IVisualCollection_iface;
    return NULL;
}

static const struct class_info collection_class =
    { RuntimeClass_Windows_UI_Composition_VisualCollection, collection_query, object_destroy_nothing };

static HRESULT visual_create(struct compositor *compositor, BOOL is_sprite, struct visual **out)
{
    struct visual *visual;
    HRESULT hr;

    if (!(visual = calloc(1, sizeof(*visual))))
        return E_OUTOFMEMORY;
    object_init(&visual->object, is_sprite ? &sprite_class : &container_class, compositor);
    visual->IVisual_iface.lpVtbl = &visual_vtbl;
    visual->IVisual2_iface.lpVtbl = &visual2_vtbl;
    visual->IContainerVisual_iface.lpVtbl = &container_vtbl;
    visual->ISpriteVisual_iface.lpVtbl = &sprite_vtbl;
    visual->is_sprite = is_sprite;
    object_init_inner(&visual->collection.object, &collection_class, &visual->object);
    visual->collection.IVisualCollection_iface.lpVtbl = &collection_vtbl;
    list_init(&visual->children);
    visual->scale.X = visual->scale.Y = visual->scale.Z = 1.0f;
    visual->opacity = 1.0f;
    visual->visibility = 1.0f;
    visual->matrix = identity_matrix;

    compositor_lock(compositor);
    hr = compositor->device->lpVtbl->CreateVisual(compositor->device, &visual->node);
    compositor_unlock(compositor);
    if (FAILED(hr))
    {
        object_Release(&visual->object);
        return hr;
    }
    *out = visual;
    return S_OK;
}

static HRESULT node_place(IDCompositionVisual *node, FLOAT x, FLOAT y, FLOAT scale_x, FLOAT scale_y)
{
    const FLOAT matrix[6] = { scale_x, 0.0f, 0.0f, scale_y, 0.0f, 0.0f };
    HRESULT hr;

    if (FAILED(hr = node->lpVtbl->SetOffsetX(node, x)) || FAILED(hr = node->lpVtbl->SetOffsetY(node, y)))
        return hr;
    return node->lpVtbl->SetTransform(node, scale_x == 1.0f && scale_y == 1.0f ? NULL : matrix);
}

static HRESULT visual_show_piece(struct visual *visual, UINT index, IDCompositionSurface *content, const FLOAT dst[4], const FLOAT src[4],
        const FLOAT clip[4])
{
    IDCompositionDesktopDevice *device = visual->object.compositor->device;
    struct piece *piece = &visual->pieces[index];
    const FLOAT scale_x = (dst[2] - dst[0]) / (src[2] - src[0]), scale_y = (dst[3] - dst[1]) / (src[3] - src[1]);
    const FLOAT bounds[4] = { 0.0f, 0.0f, clip[2] - clip[0], clip[3] - clip[1] };
    IDCompositionVisual *reference = NULL;
    HRESULT hr;
    UINT i;

    if (!piece->outer && (FAILED(hr = device->lpVtbl->CreateVisual(device, &piece->outer)) ||
            FAILED(hr = device->lpVtbl->CreateVisual(device, &piece->inner)) ||
            FAILED(hr = piece->outer->lpVtbl->AddVisual(piece->outer, piece->inner, TRUE, NULL))))
        return hr;
    if (!piece->attached)
    {
        for (i = 0; i < index; ++i)
            if (visual->pieces[i].attached)
                reference = visual->pieces[i].outer;
        if (FAILED(hr = visual->node->lpVtbl->AddVisual(visual->node, piece->outer, TRUE, reference)))
            return hr;
        piece->attached = TRUE;
    }
    if (FAILED(hr = node_place(piece->outer, clip[0], clip[1], 1.0f, 1.0f)) ||
            FAILED(hr = piece->outer->lpVtbl->SetClip(piece->outer, bounds)) ||
            FAILED(hr = node_place(piece->inner, dst[0] - clip[0] - src[0] * scale_x, dst[1] - clip[1] - src[1] * scale_y, scale_x, scale_y)))
        return hr;
    if (FAILED(hr = piece->inner->lpVtbl->SetCompositeMode(piece->inner, visual->drawn_mode - CompositionCompositeMode_SourceOver)))
        return hr;
    return piece->inner->lpVtbl->SetContent(piece->inner, (IUnknown *)content);
}

static HRESULT visual_hide_pieces(struct visual *visual, UINT first)
{
    HRESULT hr;
    UINT i;

    for (i = first; i < ARRAY_SIZE(visual->pieces); ++i)
    {
        if (!visual->pieces[i].attached)
            continue;
        if (FAILED(hr = visual->node->lpVtbl->RemoveVisual(visual->node, visual->pieces[i].outer)) ||
                FAILED(hr = visual->pieces[i].inner->lpVtbl->SetContent(visual->pieces[i].inner, NULL)))
            return hr;
        visual->pieces[i].attached = FALSE;
    }
    return S_OK;
}

static HRESULT brush_get_content(struct brush *brush, IDCompositionSurface **content, FLOAT size[2])
{
    struct surface *surface;
    HRESULT hr;

    *content = NULL;
    if (brush->type == BRUSH_COLOR)
    {
        if (FAILED(hr = brush_draw_color(brush)))
            return hr;
        *content = brush->color_surface;
        size[0] = size[1] = 1.0f;
    }
    else if (brush->type == BRUSH_SURFACE && brush->surface)
    {
        surface = impl_from_ICompositionSurface(brush->surface);
        *content = surface->surface;
        size[0] = surface->size.cx;
        size[1] = surface->size.cy;
    }
    return S_OK;
}

static HRESULT visual_paint_grid(struct visual *visual, struct brush *brush, const FLOAT size[2], UINT *used)
{
    const FLOAT insets[4] = { brush->insets.left, brush->insets.top, brush->insets.right, brush->insets.bottom };
    const FLOAT scales[4] = { brush->scales.left, brush->scales.top, brush->scales.right, brush->scales.bottom };
    IDCompositionSurface *content;
    FLOAT source[2], dst[2][4], src[2][4], sum;
    UINT x, y, i;
    HRESULT hr;

    if (!brush->source)
        return S_OK;
    if (FAILED(hr = brush_get_content(brush->source, &content, source)) || !content)
        return hr;
    for (i = 0; i < 2; ++i)
    {
        dst[i][0] = src[i][0] = 0.0f;
        dst[i][1] = insets[i] * scales[i];
        dst[i][2] = size[i] - insets[i + 2] * scales[i + 2];
        dst[i][3] = size[i];
        src[i][1] = insets[i];
        src[i][2] = source[i] - insets[i + 2];
        src[i][3] = source[i];
        /* FIXME: the insets shrink together when the visual is smaller than they are; not compared with Windows */
        sum = dst[i][1] + size[i] - dst[i][2];
        if (sum > size[i])
            dst[i][1] = dst[i][2] = dst[i][1] * size[i] / sum;
    }
    for (y = 0; y < 3; ++y)
    {
        for (x = 0; x < 3; ++x)
        {
            const FLOAT d[4] = { dst[0][x], dst[1][y], dst[0][x + 1], dst[1][y + 1] };
            FLOAT s[4] = { src[0][x], src[1][y], src[0][x + 1], src[1][y + 1] };

            if (brush->source->type == BRUSH_COLOR)
            {
                s[0] = s[1] = 0.0f;
                s[2] = s[3] = 1.0f;
            }
            if ((x == 1 && y == 1 && brush->center_hollow) || d[2] <= d[0] || d[3] <= d[1] || s[2] <= s[0] || s[3] <= s[1])
                continue;
            if (FAILED(hr = visual_show_piece(visual, *used, content, d, s, d)))
                return hr;
            ++*used;
        }
    }
    return S_OK;
}

static HRESULT visual_paint(struct visual *visual, const FLOAT size[2])
{
    struct brush *brush = visual->brush;
    const FLOAT bounds[4] = { 0.0f, 0.0f, size[0], size[1] };
    IDCompositionSurface *content;
    FLOAT source[2], dst[4], src[4] = { 0.0f }, scale_x, scale_y;
    UINT used = 0;
    HRESULT hr;

    if (!brush || size[0] <= 0.0f || size[1] <= 0.0f)
        return visual_hide_pieces(visual, 0);

    if (brush->type == BRUSH_NINE_GRID)
    {
        if (FAILED(hr = visual_paint_grid(visual, brush, size, &used)))
            return hr;
        return visual_hide_pieces(visual, used);
    }

    if (FAILED(hr = brush_get_content(brush, &content, source)))
        return hr;
    if (content)
    {
        scale_x = size[0] / source[0];
        scale_y = size[1] / source[1];
        if (brush->type == BRUSH_SURFACE && brush->stretch == CompositionStretch_None)
            scale_x = scale_y = 1.0f;
        else if (brush->type == BRUSH_SURFACE && brush->stretch == CompositionStretch_Uniform)
            scale_x = scale_y = min(scale_x, scale_y);
        else if (brush->type == BRUSH_SURFACE && brush->stretch == CompositionStretch_UniformToFill)
            scale_x = scale_y = max(scale_x, scale_y);
        src[2] = source[0];
        src[3] = source[1];
        dst[0] = (size[0] - source[0] * scale_x) * brush->horizontal_ratio;
        dst[1] = (size[1] - source[1] * scale_y) * brush->vertical_ratio;
        dst[2] = dst[0] + source[0] * scale_x;
        dst[3] = dst[1] + source[1] * scale_y;
        if (FAILED(hr = visual_show_piece(visual, used++, content, dst, src, bounds)))
            return hr;
    }
    return visual_hide_pieces(visual, used);
}

/* Takes an animation back from DirectComposition, whose description is fixed, to write its value in every frame. */
static void run_drive(struct run *run)
{
    struct compositor *compositor = run->compositor;

    run->driven = TRUE;
    list_add_tail(&compositor->driven, &run->drive_entry);
    run_update(run);
}

/* Gives the run behind a field, and its description the first time that this channel meets it. The description holds for one place. */
static HRESULT visual_bind(struct visual *visual, enum channel channel, struct object *object, const FLOAT *field, FLOAT scale, FLOAT bias,
        FLOAT place, BOOL *running, IDCompositionAnimation **animation)
{
    struct run *run;
    UINT component;

    *animation = NULL;
    run = run_find(object, field, &component);
    if (run && visual->bound[channel] == run->serial && visual->placed[channel] != place)
    {
        run_drive(run);
        run = NULL;
    }
    visual->placed[channel] = place;
    if (!(*running = run != NULL))
    {
        visual->bound[channel] = 0;
        return S_OK;
    }
    if (visual->bound[channel] == run->serial)
        return S_OK;
    /* FIXME: the animation of a visual that enters the tree late starts then, not when it was committed */
    visual->bound[channel] = run->serial;
    return run_describe(run, component, scale, bias, animation);
}

static HRESULT visual_move(struct visual *visual, UINT axis, FLOAT rest)
{
    IDCompositionVisual *node = visual->node;
    const FLOAT *field = &visual->offset.X + axis;
    IDCompositionAnimation *animation;
    BOOL running;
    HRESULT hr;

    if (FAILED(hr = visual_bind(visual, CHANNEL_OFFSET_X + axis, &visual->object, field, 1.0f, rest, rest, &running, &animation)))
        return hr;
    if (!running || animation)
        hr = axis ? node->lpVtbl->SetOffsetY(node, *field + rest) : node->lpVtbl->SetOffsetX(node, *field + rest);
    if (!animation)
        return hr;
    if (SUCCEEDED(hr))
        hr = axis ? node->lpVtbl->SetOffsetYAnimation(node, animation) : node->lpVtbl->SetOffsetXAnimation(node, animation);
    animation->lpVtbl->Release(animation);
    return hr;
}

static HRESULT visual_fade(struct visual *visual)
{
    IDCompositionVisual *node = visual->node;
    IDCompositionAnimation *animation;
    BOOL running;
    HRESULT hr;

    if (FAILED(hr = visual_bind(visual, CHANNEL_OPACITY, &visual->object, &visual->opacity, 1.0f, 0.0f, 0.0f, &running, &animation)))
        return hr;
    if (!running || animation)
        hr = node->lpVtbl->SetOpacity(node, visual->opacity > 0.0f ? min(visual->opacity, 1.0f) : 0.0f);
    if (!animation)
        return hr;
    if (SUCCEEDED(hr))
        hr = node->lpVtbl->SetOpacityAnimation(node, animation);
    animation->lpVtbl->Release(animation);
    return hr;
}

static HRESULT visual_set_matrix(struct visual *visual)
{
    IDCompositionDesktopDevice *device = visual->object.compositor->device;
    HRESULT hr;

    if (!visual->effect_matrix)
    {
        if (FAILED(hr = device->lpVtbl->CreateMatrixTransform3D(device, &visual->effect_matrix)) ||
                FAILED(hr = visual->effect->lpVtbl->SetTransform3D(visual->effect, (IDCompositionTransform3D *)visual->effect_matrix)))
            return hr;
    }
    /* FIXME: the matrix follows the scale; Microsoft does not document their order */
    if (visual->scale.X != 1.0f || visual->scale.Y != 1.0f)
        FIXME("visual %p has a scale and a matrix.\n", visual);
    return visual->effect_matrix->lpVtbl->SetMatrix(visual->effect_matrix, &visual->matrix.M11);
}

/* DWM multiplies the opacity of the effect group with the one of the visual, so that both can run at the same time. */
static HRESULT visual_apply_effect(struct visual *visual, BOOL *shown)
{
    const BOOL placed = memcmp(&visual->matrix, &identity_matrix, sizeof(identity_matrix)) != 0;
    IDCompositionDesktopDevice *device = visual->object.compositor->device;
    IDCompositionVisual *node = visual->node;
    IDCompositionAnimation *animation;
    BOOL running;
    HRESULT hr;

    if (FAILED(hr = visual_bind(visual, CHANNEL_VISIBILITY, &visual->object, &visual->visibility, 1.0f, 0.0f, 0.0f, &running, &animation)))
        return hr;
    *shown = running || visual->visibility != 0.0f;
    if (visual->effect && !running && !placed)
    {
        hr = node->lpVtbl->SetEffect(node, NULL);
        IUnknown_Release((IUnknown *)visual->effect);
        visual->effect = NULL;
        if (visual->effect_matrix)
            IUnknown_Release((IUnknown *)visual->effect_matrix);
        visual->effect_matrix = NULL;
    }
    else if (!visual->effect && (running || placed))
    {
        if (SUCCEEDED(hr = device->lpVtbl->CreateEffectGroup(device, &visual->effect)))
            hr = node->lpVtbl->SetEffect(node, (IDCompositionEffect *)visual->effect);
    }
    if (SUCCEEDED(hr) && visual->effect && (!running || animation))
        hr = visual->effect->lpVtbl->SetOpacity(visual->effect, running ? visual->visibility : 1.0f);
    if (animation)
    {
        if (SUCCEEDED(hr))
            hr = visual->effect->lpVtbl->SetOpacityAnimation(visual->effect, animation);
        animation->lpVtbl->Release(animation);
    }
    if (SUCCEEDED(hr) && (placed || visual->effect_matrix))
        hr = visual_set_matrix(visual);
    return SUCCEEDED(hr) ? node->lpVtbl->SetVisible(node, *shown) : hr;
}

static HRESULT visual_scale_axis(struct visual *visual, UINT axis)
{
    IDCompositionMatrixTransform *transform = visual->transform;
    const FLOAT *field = &visual->scale.X + axis, center = (&visual->center.X)[axis];
    IDCompositionAnimation *animation, *shift;
    struct run *run;
    UINT component;
    BOOL running;
    HRESULT hr;

    if (FAILED(hr = visual_bind(visual, CHANNEL_SCALE_X + axis, &visual->object, field, 1.0f, 0.0f, center, &running, &animation)))
        return hr;
    if (!running || animation)
    {
        if (SUCCEEDED(hr = transform->lpVtbl->SetMatrixElement(transform, axis, axis, *field)))
            hr = transform->lpVtbl->SetMatrixElement(transform, 2, axis, center * (1.0f - *field));
    }
    if (!animation)
        return hr;
    if (SUCCEEDED(hr))
        hr = transform->lpVtbl->SetMatrixElementAnimation(transform, axis, axis, animation);
    animation->lpVtbl->Release(animation);
    run = run_find(&visual->object, field, &component);
    if (FAILED(hr) || !run || FAILED(hr = run_describe(run, component, -center, center, &shift)))
        return hr;
    hr = transform->lpVtbl->SetMatrixElementAnimation(transform, 2, axis, shift);
    shift->lpVtbl->Release(shift);
    return hr;
}

static HRESULT visual_zoom(struct visual *visual)
{
    IDCompositionDesktopDevice *device = visual->object.compositor->device;
    IDCompositionVisual *node = visual->node;
    const FLOAT matrix[6] =
    {
        visual->scale.X, 0.0f, 0.0f, visual->scale.Y,
        visual->center.X * (1.0f - visual->scale.X), visual->center.Y * (1.0f - visual->scale.Y)
    };
    UINT component;
    HRESULT hr;

    if (!run_find(&visual->object, &visual->scale.X, &component) && !run_find(&visual->object, &visual->scale.Y, &component))
    {
        visual->bound[CHANNEL_SCALE_X] = visual->bound[CHANNEL_SCALE_Y] = 0;
        if (visual->transform)
        {
            IUnknown_Release((IUnknown *)visual->transform);
            visual->transform = NULL;
        }
        return node->lpVtbl->SetTransform(node, visual->scale.X == 1.0f && visual->scale.Y == 1.0f ? NULL : matrix);
    }
    if (!visual->transform)
    {
        if (FAILED(hr = device->lpVtbl->CreateMatrixTransform(device, &visual->transform)) ||
                FAILED(hr = visual->transform->lpVtbl->SetMatrix(visual->transform, matrix)) ||
                FAILED(hr = node->lpVtbl->SetTransformObject(node, (IDCompositionTransform *)visual->transform)))
            return hr;
    }
    if (FAILED(hr = visual_scale_axis(visual, 0)))
        return hr;
    return visual_scale_axis(visual, 1);
}

static HRESULT visual_clip(struct visual *visual, const FLOAT size[2])
{
    IDCompositionDesktopDevice *device = visual->object.compositor->device;
    IDCompositionVisual *node = visual->node;
    IDCompositionRectangleClip *clip;
    IDCompositionAnimation *animation;
    const FLOAT *fields[4];
    FLOAT edges[4];
    UINT i, component;
    BOOL running = FALSE;
    HRESULT hr;

    if (visual->clip)
    {
        fields[0] = &visual->clip->insets.left;
        fields[1] = &visual->clip->insets.top;
        fields[2] = &visual->clip->insets.right;
        fields[3] = &visual->clip->insets.bottom;
        for (i = 0; i < 4; ++i)
        {
            running |= run_find(&visual->clip->object, fields[i], &component) != NULL;
            edges[i] = i < 2 ? *fields[i] : size[i - 2] - *fields[i];
        }
    }
    if (!running)
    {
        memset(&visual->bound[CHANNEL_CLIP_LEFT], 0, 4 * sizeof(*visual->bound));
        if (visual->node_clip)
        {
            IUnknown_Release((IUnknown *)visual->node_clip);
            visual->node_clip = NULL;
        }
        if (visual->clip)
        {
            edges[2] = max(edges[0], edges[2]);
            edges[3] = max(edges[1], edges[3]);
        }
        return node->lpVtbl->SetClip(node, visual->clip ? edges : NULL);
    }
    if (!visual->node_clip)
    {
        if (FAILED(hr = device->lpVtbl->CreateRectangleClip(device, &visual->node_clip)) ||
                FAILED(hr = node->lpVtbl->SetClipObject(node, (IDCompositionClip *)visual->node_clip)))
            return hr;
    }
    clip = visual->node_clip;
    for (i = 0; i < 4; ++i)
    {
        HRESULT (STDMETHODCALLTYPE *const set[])(IDCompositionRectangleClip *, float) =
        {
            clip->lpVtbl->SetLeft, clip->lpVtbl->SetTop, clip->lpVtbl->SetRight, clip->lpVtbl->SetBottom
        };
        HRESULT (STDMETHODCALLTYPE *const animate[])(IDCompositionRectangleClip *, IDCompositionAnimation *) =
        {
            clip->lpVtbl->SetLeftAnimation, clip->lpVtbl->SetTopAnimation, clip->lpVtbl->SetRightAnimation, clip->lpVtbl->SetBottomAnimation
        };

        if (FAILED(hr = visual_bind(visual, CHANNEL_CLIP_LEFT + i, &visual->clip->object, fields[i], i < 2 ? 1.0f : -1.0f,
                i < 2 ? 0.0f : size[i - 2], i < 2 ? 0.0f : size[i - 2], &running, &animation)))
            return hr;
        if (!running || animation)
            hr = set[i](clip, i < 2 ? *fields[i] : size[i - 2] - *fields[i]);
        if (animation)
        {
            if (SUCCEEDED(hr))
                hr = animate[i](clip, animation);
            animation->lpVtbl->Release(animation);
        }
        if (FAILED(hr))
            return hr;
    }
    return S_OK;
}

static HRESULT visual_arrange(struct visual *visual, const FLOAT parent[2], CompositionCompositeMode mode)
{
    const FLOAT size[2] = { visual->size.X + visual->relative_size.X * parent[0], visual->size.Y + visual->relative_size.Y * parent[1] };
    struct visual *child;
    BOOL shown = TRUE;
    HRESULT hr, status;

    TRACE("visual %p, parent %p, offset {%.8e, %.8e}, size {%.8e, %.8e}, scale {%.8e, %.8e}, opacity %.8e, visibility %.8e, mode %d, "
            "clip %p, brush %p, children %d.\n", visual, visual->parent, visual->offset.X + visual->relative_offset.X * parent[0],
            visual->offset.Y + visual->relative_offset.Y * parent[1], size[0], size[1], visual->scale.X, visual->scale.Y, visual->opacity,
            visual->visibility, visual->composite_mode, visual->clip, visual->brush, visual->child_count);

    hr = visual_apply_effect(visual, &shown);
    if (!shown)
        return hr;

    if (visual->composite_mode != CompositionCompositeMode_Inherit)
        mode = visual->composite_mode;
    visual->drawn_mode = mode;
    if (SUCCEEDED(hr) && (FAILED(hr = visual_move(visual, 0, visual->relative_offset.X * parent[0] - visual->anchor.X * size[0])) ||
            FAILED(hr = visual_move(visual, 1, visual->relative_offset.Y * parent[1] - visual->anchor.Y * size[1])) ||
            FAILED(hr = visual_zoom(visual)) || FAILED(hr = visual_fade(visual)) || FAILED(hr = visual_clip(visual, size)) ||
            FAILED(hr = visual_paint(visual, size))))
        WARN("visual %p is incomplete, hr %#lx.\n", visual, hr);
    LIST_FOR_EACH_ENTRY(child, &visual->children, struct visual, entry)
        if (FAILED(status = visual_arrange(child, size, mode)) && SUCCEEDED(hr))
            hr = status;
    return hr;
}

/* ==================== Window targets ==================== */

struct target
{
    struct object object;
    ICompositionTarget ICompositionTarget_iface;
    IDesktopWindowTarget IDesktopWindowTarget_iface;
    IDCompositionTarget *target;
    struct visual *root;
    struct list entry;
    struct list window_entry;
    HWINEVENTHOOK hook;
    HWND window;
    SIZE size;
    boolean topmost;
};

static SRWLOCK windows_lock = SRWLOCK_INIT;
static struct list windows = LIST_INIT(windows);

DEFINE_IINSPECTABLE(target, ICompositionTarget, struct target)

static HRESULT WINAPI target_get_Root(ICompositionTarget *iface, IVisual **value)
{
    struct target *target = impl_from_ICompositionTarget(iface);

    if (!value)
        return E_POINTER;
    compositor_lock(target->object.compositor);
    if ((*value = target->root ? &target->root->IVisual_iface : NULL))
        IVisual_AddRef(*value);
    compositor_unlock(target->object.compositor);
    return S_OK;
}

static HRESULT target_set_root(struct target *target, struct visual *root)
{
    struct visual *previous;
    HRESULT hr = E_INVALIDARG;

    if (root)
        object_AddRef(&root->object);
    compositor_lock(target->object.compositor);
    previous = target->root;
    if (!root || root == previous || (!root->parent && !root->target))
        hr = target->target->lpVtbl->SetRoot(target->target, root ? root->node : NULL);
    if (SUCCEEDED(hr))
    {
        if (previous)
            previous->target = NULL;
        if (root)
            root->target = target;
        target->root = root;
    }
    else
    {
        previous = root;
    }
    compositor_unlock_changed(target->object.compositor);
    if (previous)
        object_Release(&previous->object);
    return hr;
}

static HRESULT WINAPI target_put_Root(ICompositionTarget *iface, IVisual *value)
{
    struct target *target = impl_from_ICompositionTarget(iface);

    TRACE("iface %p, value %p.\n", iface, value);

    if (value && (value->lpVtbl != &visual_vtbl || impl_from_IVisual(value)->object.compositor != target->object.compositor))
        return E_INVALIDARG;
    return target_set_root(target, value ? impl_from_IVisual(value) : NULL);
}

static const ICompositionTargetVtbl target_vtbl =
{
    IINSPECTABLE_ENTRIES(target),
    target_get_Root,
    target_put_Root,
};

DEFINE_IINSPECTABLE(window_target, IDesktopWindowTarget, struct target)
DEFINE_GET(window_target, IDesktopWindowTarget, IsTopmost, boolean, topmost)

static const IDesktopWindowTargetVtbl window_target_vtbl =
{
    IINSPECTABLE_ENTRIES(window_target),
    window_target_get_IsTopmost,
};

static void *target_query(struct object *object, REFIID iid)
{
    struct target *target = (struct target *)object;

    if (!iid || IsEqualGUID(iid, &IID_IDesktopWindowTarget))
        return &target->IDesktopWindowTarget_iface;
    if (IsEqualGUID(iid, &IID_ICompositionTarget))
        return &target->ICompositionTarget_iface;
    return NULL;
}

static void target_destroy(struct object *object)
{
    struct target *target = (struct target *)object;

    if (target->root)
        target_set_root(target, NULL);
    compositor_lock(object->compositor);
    list_remove(&target->entry);
    compositor_unlock(object->compositor);
    AcquireSRWLockExclusive(&windows_lock);
    list_remove(&target->window_entry);
    ReleaseSRWLockExclusive(&windows_lock);
    if (target->hook)
        UnhookWinEvent(target->hook);
    if (target->target)
        IUnknown_Release((IUnknown *)target->target);
}

static const struct class_info target_class =
    { RuntimeClass_Windows_UI_Composition_Desktop_DesktopWindowTarget, target_query, target_destroy };

/* ==================== Compositor ==================== */

static void controller_raise(struct object *object)
{
    struct controller *controller = (struct controller *)object;
    ITypedEventHandler_CompositorController_IInspectable **handlers = NULL;
    struct commit_handler *entry;
    UINT count, i = 0;

    compositor_lock(controller->compositor);
    if ((count = list_count(&controller->handlers)) && (handlers = calloc(count, sizeof(*handlers))))
    {
        LIST_FOR_EACH_ENTRY(entry, &controller->handlers, struct commit_handler, entry)
        {
            handlers[i] = entry->handler;
            ITypedEventHandler_CompositorController_IInspectable_AddRef(handlers[i++]);
        }
    }
    compositor_unlock(controller->compositor);

    for (i = 0; handlers && i < count; ++i)
    {
        ITypedEventHandler_CompositorController_IInspectable_Invoke(handlers[i], &controller->ICompositorController_iface, NULL);
        ITypedEventHandler_CompositorController_IInspectable_Release(handlers[i]);
    }
    free(handlers);
}

static void compositor_commit_object(struct object *object)
{
    HRESULT hr;

    if (FAILED(hr = compositor_commit((struct compositor *)object)))
        WARN("the commit failed, hr %#lx.\n", hr);
}

/* The first change after a commit asks the program for the next one; a compositor without a controller commits by itself. */
static void compositor_unlock_changed(struct compositor *compositor)
{
    struct controller *controller = NULL;
    BOOL commit = FALSE;

    if (!compositor->pending)
    {
        compositor->pending = TRUE;
        commit = compositor->commits_itself;
        if ((controller = compositor->controller) && InterlockedIncrement(&controller->object.ref) == 1)
        {
            InterlockedDecrement(&controller->object.ref);
            controller = NULL;
        }
    }
    compositor_unlock(compositor);

    if (commit)
        compositor_post(compositor, compositor_commit_object, &compositor->object);
    if (controller)
    {
        compositor_post(compositor, controller_raise, &controller->object);
        object_Release(&controller->object);
    }
}

static void CALLBACK compositor_tick(PTP_CALLBACK_INSTANCE instance, void *context);

static HRESULT compositor_commit(struct compositor *compositor)
{
    struct settlement *settlement;
    struct target *target;
    HRESULT hr = S_OK, status;
    FLOAT size[2];
    RECT rect;

    compositor_lock(compositor);
    if (FAILED(status = settlement_create(compositor, &settlement)))
    {
        compositor_unlock(compositor);
        return status;
    }
    compositor->pending = FALSE;
    if (compositor->color_device && FAILED(ID3D11Device_GetDeviceRemovedReason(compositor->color_device)))
    {
        ID3D11Device_Release(compositor->color_device);
        compositor->color_device = NULL;
        ++compositor->color_generation;
    }
    if (settlement)
        settlement_take(settlement);
    compositor_update_bindings(compositor);
    LIST_FOR_EACH_ENTRY(target, &compositor->targets, struct target, entry)
    {
        if (!target->root)
            continue;
        SetRectEmpty(&rect);
        GetClientRect(target->window, &rect);
        target->size.cx = rect.right;
        target->size.cy = rect.bottom;
        size[0] = rect.right;
        size[1] = rect.bottom;
        TRACE("target %p, window %p, size {%.8e, %.8e}.\n", target, target->window, size[0], size[1]);
        if (FAILED(status = visual_arrange(target->root, size, CompositionCompositeMode_SourceOver)))
        {
            ERR("the tree of window %p failed, hr %#lx.\n", target->window, status);
            hr = status;
        }
    }
    if (compositor->animated && !compositor->ticking)
    {
        ICompositor_AddRef(&compositor->ICompositor_iface);
        compositor->ticking = TRUE;
        if (!TrySubmitThreadpoolCallback(compositor_tick, compositor, NULL))
        {
            WARN("no thread drives the expressions, error %lu.\n", GetLastError());
            compositor->ticking = FALSE;
            compositor_release(compositor);
        }
    }
    status = compositor->device->lpVtbl->Commit(compositor->device);
    compositor_unlock(compositor);
    if (settlement)
    {
        ICompositor_AddRef(&compositor->ICompositor_iface);
        if (!TrySubmitThreadpoolCallback(settlement_finish, settlement, NULL))
        {
            WARN("no thread waits for the commit, error %lu.\n", GetLastError());
            settlement_finish(NULL, settlement);
        }
    }
    return FAILED(status) ? status : hr;
}

/* The trees of a window follow its size without the program. */
static void CALLBACK window_moved(HWINEVENTHOOK hook, DWORD event, HWND window, LONG id, LONG child, DWORD thread, DWORD time)
{
    struct compositor *compositor = NULL;
    struct target *target;
    BOOL resized = FALSE;
    RECT rect;

    if (id != OBJID_WINDOW)
        return;
    AcquireSRWLockShared(&windows_lock);
    LIST_FOR_EACH_ENTRY(target, &windows, struct target, window_entry)
    {
        if (target->hook != hook || target->window != window)
            continue;
        compositor = target->object.compositor;
        ICompositor_AddRef(&compositor->ICompositor_iface);
        break;
    }
    ReleaseSRWLockShared(&windows_lock);
    if (!compositor)
        return;

    compositor_lock(compositor);
    if (GetClientRect(window, &rect))
        LIST_FOR_EACH_ENTRY(target, &compositor->targets, struct target, entry)
            resized |= target->window == window && target->root && (target->size.cx != rect.right || target->size.cy != rect.bottom);
    /* FIXME: the size waits for the changes that the program has yet to commit */
    if (resized && !compositor->pending)
        compositor_commit(compositor);
    compositor_unlock(compositor);
    compositor_release(compositor);
}

/* Follows the animated operands of expressions frame by frame. What the application has not committed yet stays its own. */
static void CALLBACK compositor_tick(PTP_CALLBACK_INSTANCE instance, void *context)
{
    struct compositor *compositor = context;
    BOOL animated;

    CallbackMayRunLong(instance);
    do
    {
        wait_frame(1);
        compositor_lock(compositor);
        if (compositor->pending)
            compositor_update_bindings(compositor);
        else
            compositor_commit(compositor);
        animated = compositor->ticking = compositor->animated;
        compositor_unlock(compositor);
    }
    while (animated);
    compositor_release(compositor);
}

DEFINE_IINSPECTABLE(compositor, ICompositor, struct compositor)

#define COMPOSITOR_STUB(pfx, iface_type, name, params) \
    static HRESULT WINAPI pfx##_##name params \
    { \
        FIXME("iface %p stub!\n", iface); \
        return E_NOTIMPL; \
    }


static HRESULT WINAPI compositor_CreateColorKeyFrameAnimation(ICompositor *iface, IColorKeyFrameAnimation **result)
{
    struct animation *animation;

    TRACE("iface %p, result %p.\n", iface, result);

    if (!result)
        return E_POINTER;
    animation = animation_create(impl_from_ICompositor(iface), VALUE_COLOR);
    *result = animation ? &animation->IColorKeyFrameAnimation_iface : NULL;
    return animation ? S_OK : E_OUTOFMEMORY;
}

static HRESULT compositor_new_brush(struct compositor *compositor, enum brush_type type, struct brush **brush, void *result)
{
    if (!result)
        return E_POINTER;
    *(void **)result = NULL;
    return (*brush = brush_create(compositor, type)) ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI compositor_CreateColorBrushWithColor(ICompositor *iface, Color color, ICompositionColorBrush **result)
{
    struct brush *brush;
    HRESULT hr;

    TRACE("iface %p, result %p.\n", iface, result);

    if (FAILED(hr = compositor_new_brush(impl_from_ICompositor(iface), BRUSH_COLOR, &brush, result)))
        return hr;
    brush->color = color;
    *result = &brush->ICompositionColorBrush_iface;
    return S_OK;
}

static HRESULT WINAPI compositor_CreateColorBrush(ICompositor *iface, ICompositionColorBrush **result)
{
    static const Color transparent;
    return compositor_CreateColorBrushWithColor(iface, transparent, result);
}

static HRESULT WINAPI compositor_CreateContainerVisual(ICompositor *iface, IContainerVisual **result)
{
    struct visual *visual;
    HRESULT hr;

    TRACE("iface %p, result %p.\n", iface, result);

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (SUCCEEDED(hr = visual_create(impl_from_ICompositor(iface), FALSE, &visual)))
        *result = &visual->IContainerVisual_iface;
    return hr;
}

static HRESULT WINAPI compositor_CreateCubicBezierEasingFunction(ICompositor *iface, Vector2 point1, Vector2 point2,
        ICubicBezierEasingFunction **result)
{
    struct easing *easing;

    TRACE("iface %p, point1 {%.8e, %.8e}, point2 {%.8e, %.8e}, result %p.\n", iface, point1.X, point1.Y, point2.X, point2.Y, result);

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (!(easing = easing_create(impl_from_ICompositor(iface), EASE_BEZIER)))
        return E_OUTOFMEMORY;
    easing->ease.points[0] = point1;
    easing->ease.points[1] = point2;
    *result = &easing->ICubicBezierEasingFunction_iface;
    return S_OK;
}

COMPOSITOR_STUB(compositor, ICompositor, CreateEffectFactory, (ICompositor *iface, __x_ABI_CWindows_CGraphics_CEffects_CIGraphicsEffect *effect, ICompositionEffectFactory **result))
COMPOSITOR_STUB(compositor, ICompositor, CreateEffectFactoryWithProperties, (ICompositor *iface, __x_ABI_CWindows_CGraphics_CEffects_CIGraphicsEffect *effect, __FIIterable_1_HSTRING *animatable, ICompositionEffectFactory **result))

static HRESULT WINAPI compositor_CreateExpressionAnimationWithExpression(ICompositor *iface, HSTRING expression, IExpressionAnimation **result)
{
    struct animation *animation;
    HRESULT hr;

    TRACE("iface %p, expression %s, result %p.\n", iface, debugstr_hstring(expression), result);

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (!(animation = animation_create(impl_from_ICompositor(iface), VALUE_SCALAR)))
        return E_OUTOFMEMORY;
    animation->object.class = &expression_class;
    animation->is_expression = TRUE;
    if (FAILED(hr = WindowsDuplicateString(expression, &animation->expression)))
    {
        object_Release(&animation->object);
        return hr;
    }
    *result = &animation->IExpressionAnimation_iface;
    return S_OK;
}

static HRESULT WINAPI compositor_CreateExpressionAnimation(ICompositor *iface, IExpressionAnimation **result)
{
    return compositor_CreateExpressionAnimationWithExpression(iface, NULL, result);
}

static HRESULT WINAPI compositor_CreateInsetClipWithInsets(ICompositor *iface, FLOAT left, FLOAT top, FLOAT right, FLOAT bottom, IInsetClip **result)
{
    struct clip *clip;

    TRACE("iface %p, result %p.\n", iface, result);

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (!(clip = calloc(1, sizeof(*clip))))
        return E_OUTOFMEMORY;
    object_init(&clip->object, &clip_class, impl_from_ICompositor(iface));
    clip->ICompositionClip_iface.lpVtbl = &clip_vtbl;
    clip->IInsetClip_iface.lpVtbl = &inset_clip_vtbl;
    clip->insets.left = left;
    clip->insets.top = top;
    clip->insets.right = right;
    clip->insets.bottom = bottom;
    *result = &clip->IInsetClip_iface;
    return S_OK;
}

static HRESULT WINAPI compositor_CreateInsetClip(ICompositor *iface, IInsetClip **result)
{
    return compositor_CreateInsetClipWithInsets(iface, 0.0f, 0.0f, 0.0f, 0.0f, result);
}

static HRESULT WINAPI compositor_CreateLinearEasingFunction(ICompositor *iface, ILinearEasingFunction **result)
{
    struct easing *easing;

    TRACE("iface %p, result %p.\n", iface, result);

    if (!result)
        return E_POINTER;
    easing = easing_create(impl_from_ICompositor(iface), EASE_LINEAR);
    *result = easing ? &easing->ILinearEasingFunction_iface : NULL;
    return easing ? S_OK : E_OUTOFMEMORY;
}


static HRESULT WINAPI compositor_CreatePropertySet(ICompositor *iface, ICompositionPropertySet **result)
{
    struct property_set *set;

    TRACE("iface %p, result %p.\n", iface, result);

    if (!result)
        return E_POINTER;
    set = property_set_create(impl_from_ICompositor(iface), NULL);
    *result = set ? &set->ICompositionPropertySet_iface : NULL;
    return set ? S_OK : E_OUTOFMEMORY;
}


static HRESULT WINAPI compositor_CreateQuaternionKeyFrameAnimation(ICompositor *iface, IQuaternionKeyFrameAnimation **result)
{
    struct animation *animation;

    TRACE("iface %p, result %p.\n", iface, result);

    if (!result)
        return E_POINTER;
    animation = animation_create(impl_from_ICompositor(iface), VALUE_QUATERNION);
    *result = animation ? &animation->IQuaternionKeyFrameAnimation_iface : NULL;
    return animation ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI compositor_CreateScalarKeyFrameAnimation(ICompositor *iface, IScalarKeyFrameAnimation **result)
{
    struct animation *animation;

    TRACE("iface %p, result %p.\n", iface, result);

    if (!result)
        return E_POINTER;
    animation = animation_create(impl_from_ICompositor(iface), VALUE_SCALAR);
    *result = animation ? &animation->IScalarKeyFrameAnimation_iface : NULL;
    return animation ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI compositor_CreateScopedBatch(ICompositor *iface, CompositionBatchTypes type, ICompositionScopedBatch **result)
{
    struct compositor *compositor = impl_from_ICompositor(iface);
    struct batch *batch;

    TRACE("iface %p, type %#x, result %p.\n", iface, type, result);

    if (!result)
        return E_POINTER;
    compositor_lock(compositor);
    batch = batch_create(compositor, FALSE, type);
    compositor_unlock(compositor);
    *result = batch ? &batch->ICompositionScopedBatch_iface : NULL;
    return batch ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI compositor_CreateSpriteVisual(ICompositor *iface, ISpriteVisual **result)
{
    struct visual *visual;
    HRESULT hr;

    TRACE("iface %p, result %p.\n", iface, result);

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (SUCCEEDED(hr = visual_create(impl_from_ICompositor(iface), TRUE, &visual)))
        *result = &visual->ISpriteVisual_iface;
    return hr;
}

static HRESULT WINAPI compositor_CreateSurfaceBrush(ICompositor *iface, ICompositionSurfaceBrush **result)
{
    struct brush *brush;
    HRESULT hr;

    TRACE("iface %p, result %p.\n", iface, result);

    if (FAILED(hr = compositor_new_brush(impl_from_ICompositor(iface), BRUSH_SURFACE, &brush, result)))
        return hr;
    *result = &brush->ICompositionSurfaceBrush_iface;
    return S_OK;
}

static HRESULT WINAPI compositor_CreateSurfaceBrushWithSurface(ICompositor *iface, ICompositionSurface *surface, ICompositionSurfaceBrush **result)
{
    HRESULT hr;

    if (FAILED(hr = compositor_CreateSurfaceBrush(iface, result)))
        return hr;
    if (FAILED(hr = ICompositionSurfaceBrush_put_Surface(*result, surface)))
    {
        ICompositionSurfaceBrush_Release(*result);
        *result = NULL;
    }
    return hr;
}

COMPOSITOR_STUB(compositor, ICompositor, CreateTargetForCurrentView, (ICompositor *iface, ICompositionTarget **result))

static HRESULT WINAPI compositor_CreateVector2KeyFrameAnimation(ICompositor *iface, IVector2KeyFrameAnimation **result)
{
    struct animation *animation;

    TRACE("iface %p, result %p.\n", iface, result);

    if (!result)
        return E_POINTER;
    animation = animation_create(impl_from_ICompositor(iface), VALUE_VECTOR2);
    *result = animation ? &animation->IVector2KeyFrameAnimation_iface : NULL;
    return animation ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI compositor_CreateVector3KeyFrameAnimation(ICompositor *iface, IVector3KeyFrameAnimation **result)
{
    struct animation *animation;

    TRACE("iface %p, result %p.\n", iface, result);

    if (!result)
        return E_POINTER;
    animation = animation_create(impl_from_ICompositor(iface), VALUE_VECTOR3);
    *result = animation ? &animation->IVector3KeyFrameAnimation_iface : NULL;
    return animation ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI compositor_CreateVector4KeyFrameAnimation(ICompositor *iface, IVector4KeyFrameAnimation **result)
{
    struct animation *animation;

    TRACE("iface %p, result %p.\n", iface, result);

    if (!result)
        return E_POINTER;
    animation = animation_create(impl_from_ICompositor(iface), VALUE_VECTOR4);
    *result = animation ? &animation->IVector4KeyFrameAnimation_iface : NULL;
    return animation ? S_OK : E_OUTOFMEMORY;
}

/* The compositor owns one reference to a commit batch until its commit. */
static HRESULT WINAPI compositor_GetCommitBatch(ICompositor *iface, CompositionBatchTypes type, ICompositionCommitBatch **result)
{
    struct compositor *compositor = impl_from_ICompositor(iface);
    struct batch *batch = NULL, *entry;
    struct run *run;

    TRACE("iface %p, type %#x, result %p.\n", iface, type, result);

    if (!result)
        return E_POINTER;
    *result = NULL;
    compositor_lock(compositor);
    LIST_FOR_EACH_ENTRY(entry, &compositor->batches, struct batch, entry)
    {
        if (entry->is_commit && entry->types == type)
        {
            batch = entry;
            break;
        }
    }
    if (!batch)
    {
        if (!(batch = batch_create(compositor, TRUE, type)))
        {
            compositor_unlock(compositor);
            return E_OUTOFMEMORY;
        }
        LIST_FOR_EACH_ENTRY(run, &compositor->runs, struct run, commit_entry)
        {
            if (batch_takes(batch, !run->iterations) && SUCCEEDED(run_join(run, batch)))
                object_AddRef(&batch->object);
        }
    }
    object_AddRef(&batch->object);
    *result = &batch->ICompositionCommitBatch_iface;
    compositor_unlock_changed(compositor);
    return S_OK;
}

static const ICompositorVtbl compositor_vtbl =
{
    IINSPECTABLE_ENTRIES(compositor),
    compositor_CreateColorKeyFrameAnimation,
    compositor_CreateColorBrush,
    compositor_CreateColorBrushWithColor,
    compositor_CreateContainerVisual,
    compositor_CreateCubicBezierEasingFunction,
    compositor_CreateEffectFactory,
    compositor_CreateEffectFactoryWithProperties,
    compositor_CreateExpressionAnimation,
    compositor_CreateExpressionAnimationWithExpression,
    compositor_CreateInsetClip,
    compositor_CreateInsetClipWithInsets,
    compositor_CreateLinearEasingFunction,
    compositor_CreatePropertySet,
    compositor_CreateQuaternionKeyFrameAnimation,
    compositor_CreateScalarKeyFrameAnimation,
    compositor_CreateScopedBatch,
    compositor_CreateSpriteVisual,
    compositor_CreateSurfaceBrush,
    compositor_CreateSurfaceBrushWithSurface,
    compositor_CreateTargetForCurrentView,
    compositor_CreateVector2KeyFrameAnimation,
    compositor_CreateVector3KeyFrameAnimation,
    compositor_CreateVector4KeyFrameAnimation,
    compositor_GetCommitBatch,
};

#define UNDEFINED_CLASS(name) __x_ABI_CWindows_CUI_CComposition_C##name

DEFINE_IINSPECTABLE(compositor2, ICompositor2, struct compositor)
COMPOSITOR_STUB(compositor2, ICompositor2, CreateAmbientLight, (ICompositor2 *iface, UNDEFINED_CLASS(IAmbientLight) **result))
COMPOSITOR_STUB(compositor2, ICompositor2, CreateAnimationGroup, (ICompositor2 *iface, UNDEFINED_CLASS(ICompositionAnimationGroup) **result))
COMPOSITOR_STUB(compositor2, ICompositor2, CreateBackdropBrush, (ICompositor2 *iface, ICompositionBackdropBrush **result))
COMPOSITOR_STUB(compositor2, ICompositor2, CreateDistantLight, (ICompositor2 *iface, UNDEFINED_CLASS(IDistantLight) **result))
COMPOSITOR_STUB(compositor2, ICompositor2, CreateDropShadow, (ICompositor2 *iface, UNDEFINED_CLASS(IDropShadow) **result))
COMPOSITOR_STUB(compositor2, ICompositor2, CreateImplicitAnimationCollection, (ICompositor2 *iface, UNDEFINED_CLASS(IImplicitAnimationCollection) **result))
COMPOSITOR_STUB(compositor2, ICompositor2, CreateLayerVisual, (ICompositor2 *iface, UNDEFINED_CLASS(ILayerVisual) **result))
COMPOSITOR_STUB(compositor2, ICompositor2, CreateMaskBrush, (ICompositor2 *iface, UNDEFINED_CLASS(ICompositionMaskBrush) **result))

static HRESULT WINAPI compositor2_CreateNineGridBrush(ICompositor2 *iface, ICompositionNineGridBrush **result)
{
    struct brush *brush;
    HRESULT hr;

    TRACE("iface %p, result %p.\n", iface, result);

    if (FAILED(hr = compositor_new_brush(impl_from_ICompositor2(iface), BRUSH_NINE_GRID, &brush, result)))
        return hr;
    *result = &brush->ICompositionNineGridBrush_iface;
    return S_OK;
}

COMPOSITOR_STUB(compositor2, ICompositor2, CreatePointLight, (ICompositor2 *iface, UNDEFINED_CLASS(IPointLight) **result))
COMPOSITOR_STUB(compositor2, ICompositor2, CreateSpotLight, (ICompositor2 *iface, UNDEFINED_CLASS(ISpotLight) **result))

static HRESULT WINAPI compositor2_CreateStepEasingFunctionWithStepCount(ICompositor2 *iface, INT32 count, IStepEasingFunction **result)
{
    struct easing *easing;

    TRACE("iface %p, count %d, result %p.\n", iface, count, result);

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (count <= 0)
        return E_INVALIDARG;
    if (!(easing = easing_create(impl_from_ICompositor2(iface), EASE_STEPS)))
        return E_OUTOFMEMORY;
    easing->ease.steps = easing->ease.last_step = count;
    *result = &easing->IStepEasingFunction_iface;
    return S_OK;
}

static HRESULT WINAPI compositor2_CreateStepEasingFunction(ICompositor2 *iface, IStepEasingFunction **result)
{
    return compositor2_CreateStepEasingFunctionWithStepCount(iface, 1, result);
}

static const ICompositor2Vtbl compositor2_vtbl =
{
    IINSPECTABLE_ENTRIES(compositor2),
    compositor2_CreateAmbientLight,
    compositor2_CreateAnimationGroup,
    compositor2_CreateBackdropBrush,
    compositor2_CreateDistantLight,
    compositor2_CreateDropShadow,
    compositor2_CreateImplicitAnimationCollection,
    compositor2_CreateLayerVisual,
    compositor2_CreateMaskBrush,
    compositor2_CreateNineGridBrush,
    compositor2_CreatePointLight,
    compositor2_CreateSpotLight,
    compositor2_CreateStepEasingFunction,
    compositor2_CreateStepEasingFunctionWithStepCount,
};

DEFINE_IINSPECTABLE(compositor6, ICompositor6, struct compositor)
COMPOSITOR_STUB(compositor6, ICompositor6, CreateGeometricClip, (ICompositor6 *iface, UNDEFINED_CLASS(ICompositionGeometricClip) **result))
COMPOSITOR_STUB(compositor6, ICompositor6, CreateGeometricClipWithGeometry, (ICompositor6 *iface,
        UNDEFINED_CLASS(ICompositionGeometry) *geometry, UNDEFINED_CLASS(ICompositionGeometricClip) **result))
COMPOSITOR_STUB(compositor6, ICompositor6, CreateRedirectVisual, (ICompositor6 *iface, UNDEFINED_CLASS(IRedirectVisual) **result))
COMPOSITOR_STUB(compositor6, ICompositor6, CreateRedirectVisualWithSourceVisual, (ICompositor6 *iface, IVisual *source,
        UNDEFINED_CLASS(IRedirectVisual) **result))

static HRESULT WINAPI compositor6_CreateBooleanKeyFrameAnimation(ICompositor6 *iface, IBooleanKeyFrameAnimation **result)
{
    struct animation *animation;

    TRACE("iface %p, result %p.\n", iface, result);

    if (!result)
        return E_POINTER;
    animation = animation_create(impl_from_ICompositor6(iface), VALUE_BOOLEAN);
    *result = animation ? &animation->IBooleanKeyFrameAnimation_iface : NULL;
    return animation ? S_OK : E_OUTOFMEMORY;
}

static const ICompositor6Vtbl compositor6_vtbl =
{
    IINSPECTABLE_ENTRIES(compositor6),
    compositor6_CreateGeometricClip,
    compositor6_CreateGeometricClipWithGeometry,
    compositor6_CreateRedirectVisual,
    compositor6_CreateRedirectVisualWithSourceVisual,
    compositor6_CreateBooleanKeyFrameAnimation,
};

DEFINE_IINSPECTABLE(wallpaper, ICompositorWithBlurredWallpaperBackdropBrush, struct compositor)
COMPOSITOR_STUB(wallpaper, ICompositorWithBlurredWallpaperBackdropBrush, TryCreateBlurredWallpaperBackdropBrush,
        (ICompositorWithBlurredWallpaperBackdropBrush *iface, ICompositionBackdropBrush **result))

static const ICompositorWithBlurredWallpaperBackdropBrushVtbl wallpaper_vtbl =
{
    IINSPECTABLE_ENTRIES(wallpaper),
    wallpaper_TryCreateBlurredWallpaperBackdropBrush,
};

DEFINE_IUNKNOWN(interop, ICompositorInterop, struct compositor)
COMPOSITOR_STUB(interop, ICompositorInterop, CreateCompositionSurfaceForHandle, (ICompositorInterop *iface, HANDLE swapchain, ICompositionSurface **result))
COMPOSITOR_STUB(interop, ICompositorInterop, CreateCompositionSurfaceForSwapChain, (ICompositorInterop *iface, IUnknown *swapchain, ICompositionSurface **result))

static HRESULT WINAPI interop_CreateGraphicsDevice(ICompositorInterop *iface, IUnknown *rendering_device, ICompositionGraphicsDevice **result)
{
    struct compositor *compositor = impl_from_ICompositorInterop(iface);
    struct graphics_device *device;
    HRESULT hr;

    TRACE("iface %p, rendering_device %p, result %p.\n", iface, rendering_device, result);

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (!rendering_device)
        return E_INVALIDARG;
    if (!(device = calloc(1, sizeof(*device))))
        return E_OUTOFMEMORY;
    object_init(&device->object, &graphics_device_class, compositor);
    device->ICompositionGraphicsDevice_iface.lpVtbl = &graphics_device_vtbl;
    device->ICompositionGraphicsDeviceInterop_iface.lpVtbl = &graphics_device_interop_vtbl;
    device->rendering_device = rendering_device;
    IUnknown_AddRef(rendering_device);
    if (FAILED(hr = compositor->device->lpVtbl->CreateSurfaceFactory(compositor->device, rendering_device, (IUnknown **)&device->factory)))
    {
        object_Release(&device->object);
        return hr;
    }
    *result = &device->ICompositionGraphicsDevice_iface;
    return S_OK;
}

static const ICompositorInteropVtbl interop_vtbl =
{
    IUNKNOWN_ENTRIES(interop),
    interop_CreateCompositionSurfaceForHandle,
    interop_CreateCompositionSurfaceForSwapChain,
    interop_CreateGraphicsDevice,
};

DEFINE_IUNKNOWN(desktop, ICompositorDesktopInterop, struct compositor)

static HRESULT WINAPI desktop_CreateDesktopWindowTarget(ICompositorDesktopInterop *iface, HWND window, BOOL topmost, IDesktopWindowTarget **result)
{
    struct compositor *compositor = impl_from_ICompositorDesktopInterop(iface);
    struct target *target;
    DWORD thread, process;
    HRESULT hr;

    TRACE("iface %p, window %p, topmost %d, result %p.\n", iface, window, topmost, result);

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (!(target = calloc(1, sizeof(*target))))
        return E_OUTOFMEMORY;
    object_init(&target->object, &target_class, compositor);
    target->ICompositionTarget_iface.lpVtbl = &target_vtbl;
    target->IDesktopWindowTarget_iface.lpVtbl = &window_target_vtbl;
    target->window = window;
    target->topmost = !!topmost;
    list_init(&target->entry);
    list_init(&target->window_entry);
    compositor_lock(compositor);
    if (SUCCEEDED(hr = compositor->device->lpVtbl->CreateTargetForHwnd(compositor->device, window, topmost, &target->target)))
        list_add_tail(&compositor->targets, &target->entry);
    compositor_unlock(compositor);
    if (FAILED(hr))
    {
        object_Release(&target->object);
        return hr;
    }
    AcquireSRWLockExclusive(&windows_lock);
    list_add_tail(&windows, &target->window_entry);
    thread = GetWindowThreadProcessId(window, &process);
    target->hook = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, NULL, window_moved, process, thread,
            WINEVENT_OUTOFCONTEXT);
    ReleaseSRWLockExclusive(&windows_lock);
    if (!target->hook)
        WARN("the tree will not follow the size of window %p, error %lu.\n", window, GetLastError());
    *result = &target->IDesktopWindowTarget_iface;
    return S_OK;
}

COMPOSITOR_STUB(desktop, ICompositorDesktopInterop, EnsureOnThread, (ICompositorDesktopInterop *iface, DWORD thread))

static const ICompositorDesktopInteropVtbl desktop_vtbl =
{
    IUNKNOWN_ENTRIES(desktop),
    desktop_CreateDesktopWindowTarget,
    desktop_EnsureOnThread,
};

static void *compositor_query(struct object *object, REFIID iid)
{
    struct compositor *compositor = (struct compositor *)object;

    if (!iid || IsEqualGUID(iid, &IID_ICompositor))
        return &compositor->ICompositor_iface;
    if (IsEqualGUID(iid, &IID_ICompositor2))
        return &compositor->ICompositor2_iface;
    if (IsEqualGUID(iid, &IID_ICompositor6))
        return &compositor->ICompositor6_iface;
    if (IsEqualGUID(iid, &IID_ICompositorWithBlurredWallpaperBackdropBrush))
        return &compositor->ICompositorWithBlurredWallpaperBackdropBrush_iface;
    if (IsEqualGUID(iid, &IID_ICompositorInterop))
        return &compositor->ICompositorInterop_iface;
    if (IsEqualGUID(iid, &IID_ICompositorDesktopInterop))
        return &compositor->ICompositorDesktopInterop_iface;
    return NULL;
}

static void compositor_destroy(struct object *object)
{
    struct compositor *compositor = (struct compositor *)object;

    if (compositor->device)
    {
        compositor->device->lpVtbl->Commit(compositor->device);
        IUnknown_Release((IUnknown *)compositor->device);
    }
    if (compositor->color_device)
        ID3D11Device_Release(compositor->color_device);
    if (compositor->queue)
        IDispatcherQueue_Release(compositor->queue);
    DeleteCriticalSection(&compositor->cs);
}

static const struct class_info compositor_class = { RuntimeClass_Windows_UI_Composition_Compositor, compositor_query, compositor_destroy };

static IDispatcherQueue *current_dispatcher_queue(void)
{
    IDispatcherQueueStatics *statics;
    IDispatcherQueue *queue = NULL;
    HSTRING_HEADER header;
    HSTRING name;

    WindowsCreateStringReference(RuntimeClass_Windows_System_DispatcherQueue, ARRAY_SIZE(RuntimeClass_Windows_System_DispatcherQueue) - 1,
            &header, &name);
    if (FAILED(RoGetActivationFactory(name, &IID_IDispatcherQueueStatics, (void **)&statics)))
        return NULL;
    IDispatcherQueueStatics_GetForCurrentThread(statics, &queue);
    IDispatcherQueueStatics_Release(statics);
    return queue;
}

static HRESULT compositor_create(struct compositor **out)
{
    struct compositor *compositor;
    HRESULT hr;

    if (!(compositor = calloc(1, sizeof(*compositor))))
        return E_OUTOFMEMORY;
    object_init(&compositor->object, &compositor_class, NULL);
    compositor->ICompositor_iface.lpVtbl = &compositor_vtbl;
    compositor->ICompositor2_iface.lpVtbl = &compositor2_vtbl;
    compositor->ICompositor6_iface.lpVtbl = &compositor6_vtbl;
    compositor->ICompositorWithBlurredWallpaperBackdropBrush_iface.lpVtbl = &wallpaper_vtbl;
    compositor->ICompositorInterop_iface.lpVtbl = &interop_vtbl;
    compositor->ICompositorDesktopInterop_iface.lpVtbl = &desktop_vtbl;
    InitializeCriticalSection(&compositor->cs);
    list_init(&compositor->targets);
    list_init(&compositor->runs);
    list_init(&compositor->batches);
    list_init(&compositor->bindings);
    list_init(&compositor->driven);
    list_init(&compositor->garbage);
    if (!(compositor->queue = current_dispatcher_queue()))
    {
        WARN("the thread has no dispatcher queue.\n");
        compositor_release(compositor);
        return E_ACCESSDENIED;
    }
    if (FAILED(hr = DCompositionCreateDevice3(NULL, &IID_IDCompositionDesktopDevice_local, (void **)&compositor->device)))
    {
        compositor_release(compositor);
        return hr;
    }
    *out = compositor;
    return S_OK;
}

/* ==================== Commit completion ==================== */

struct commit_action
{
    struct object object;
    IAsyncAction IAsyncAction_iface;
    IAsyncInfo IAsyncInfo_iface;
    CRITICAL_SECTION cs;
    struct compositor *compositor;
    IAsyncActionCompletedHandler *handler;
    BOOL handler_set;
    AsyncStatus status;
    HRESULT result;
    HRESULT wait;
};

DEFINE_IINSPECTABLE(action, IAsyncAction, struct commit_action)

static HRESULT WINAPI action_put_Completed(IAsyncAction *iface, IAsyncActionCompletedHandler *handler)
{
    struct commit_action *action = impl_from_IAsyncAction(iface);
    AsyncStatus status;

    TRACE("iface %p, handler %p.\n", iface, handler);

    EnterCriticalSection(&action->cs);
    if (action->handler_set)
    {
        LeaveCriticalSection(&action->cs);
        return E_ILLEGAL_DELEGATE_ASSIGNMENT;
    }
    action->handler_set = TRUE;
    status = action->status;
    if (status == Started && (action->handler = handler))
        IAsyncActionCompletedHandler_AddRef(handler);
    LeaveCriticalSection(&action->cs);
    if (status != Started && handler)
        IAsyncActionCompletedHandler_Invoke(handler, iface, status);
    return S_OK;
}

static HRESULT WINAPI action_get_Completed(IAsyncAction *iface, IAsyncActionCompletedHandler **handler)
{
    struct commit_action *action = impl_from_IAsyncAction(iface);

    if (!handler)
        return E_POINTER;
    EnterCriticalSection(&action->cs);
    if ((*handler = action->handler))
        IAsyncActionCompletedHandler_AddRef(*handler);
    LeaveCriticalSection(&action->cs);
    return S_OK;
}

static HRESULT WINAPI action_GetResults(IAsyncAction *iface)
{
    struct commit_action *action = impl_from_IAsyncAction(iface);
    HRESULT hr;

    EnterCriticalSection(&action->cs);
    hr = action->status == Started ? E_ILLEGAL_METHOD_CALL : action->result;
    LeaveCriticalSection(&action->cs);
    return hr;
}

static const IAsyncActionVtbl action_vtbl =
{
    IINSPECTABLE_ENTRIES(action),
    action_put_Completed,
    action_get_Completed,
    action_GetResults,
};

DEFINE_IINSPECTABLE(action_info, IAsyncInfo, struct commit_action)

static HRESULT WINAPI action_info_get_Id(IAsyncInfo *iface, UINT32 *id)
{
    if (!id)
        return E_POINTER;
    *id = 1;
    return S_OK;
}

static HRESULT WINAPI action_info_get_Status(IAsyncInfo *iface, AsyncStatus *status)
{
    struct commit_action *action = impl_from_IAsyncInfo(iface);

    if (!status)
        return E_POINTER;
    EnterCriticalSection(&action->cs);
    *status = action->status;
    LeaveCriticalSection(&action->cs);
    return S_OK;
}

static HRESULT WINAPI action_info_get_ErrorCode(IAsyncInfo *iface, HRESULT *code)
{
    struct commit_action *action = impl_from_IAsyncInfo(iface);

    if (!code)
        return E_POINTER;
    EnterCriticalSection(&action->cs);
    *code = action->result;
    LeaveCriticalSection(&action->cs);
    return S_OK;
}

static void action_finish(struct commit_action *action, AsyncStatus status, HRESULT result)
{
    IAsyncActionCompletedHandler *handler;

    EnterCriticalSection(&action->cs);
    if (action->status != Started)
    {
        LeaveCriticalSection(&action->cs);
        return;
    }
    action->status = status;
    action->result = result;
    handler = action->handler;
    action->handler = NULL;
    LeaveCriticalSection(&action->cs);
    if (handler)
    {
        IAsyncActionCompletedHandler_Invoke(handler, &action->IAsyncAction_iface, status);
        IAsyncActionCompletedHandler_Release(handler);
    }
}

static HRESULT WINAPI action_info_Cancel(IAsyncInfo *iface)
{
    TRACE("iface %p.\n", iface);
    action_finish(impl_from_IAsyncInfo(iface), Canceled, E_ABORT);
    return S_OK;
}

static HRESULT WINAPI action_info_Close(IAsyncInfo *iface)
{
    struct commit_action *action = impl_from_IAsyncInfo(iface);
    HRESULT hr;

    TRACE("iface %p.\n", iface);

    EnterCriticalSection(&action->cs);
    hr = action->status == Started ? E_ILLEGAL_STATE_CHANGE : S_OK;
    LeaveCriticalSection(&action->cs);
    return hr;
}

static const IAsyncInfoVtbl action_info_vtbl =
{
    IINSPECTABLE_ENTRIES(action_info),
    action_info_get_Id,
    action_info_get_Status,
    action_info_get_ErrorCode,
    action_info_Cancel,
    action_info_Close,
};

static void *action_query(struct object *object, REFIID iid)
{
    struct commit_action *action = (struct commit_action *)object;

    if (!iid || IsEqualGUID(iid, &IID_IAsyncAction))
        return &action->IAsyncAction_iface;
    if (IsEqualGUID(iid, &IID_IAsyncInfo))
        return &action->IAsyncInfo_iface;
    return NULL;
}

static void action_destroy(struct object *object)
{
    struct commit_action *action = (struct commit_action *)object;

    if (action->handler)
        IAsyncActionCompletedHandler_Release(action->handler);
    compositor_release(action->compositor);
    DeleteCriticalSection(&action->cs);
}

static const struct class_info action_class = { L"Windows.Foundation.IAsyncAction", action_query, action_destroy, TRUE };

static void action_finish_wait(struct object *object)
{
    struct commit_action *action = (struct commit_action *)object;

    action_finish(action, SUCCEEDED(action->wait) ? Completed : Error, action->wait);
}

static void CALLBACK action_wait(PTP_CALLBACK_INSTANCE instance, void *context)
{
    struct commit_action *action = context;
    IDCompositionDesktopDevice *device = action->compositor->device;

    action->wait = device->lpVtbl->WaitForCommitCompletion(device);
    compositor_post(action->compositor, action_finish_wait, &action->object);
    object_Release(&action->object);
}

/* ==================== CompositorController ==================== */

DEFINE_IINSPECTABLE(controller, ICompositorController, struct controller)

static HRESULT WINAPI controller_get_Compositor(ICompositorController *iface, ICompositor **value)
{
    if (!value)
        return E_POINTER;
    *value = &impl_from_ICompositorController(iface)->compositor->ICompositor_iface;
    ICompositor_AddRef(*value);
    return S_OK;
}

static HRESULT WINAPI controller_Commit(ICompositorController *iface)
{
    TRACE("iface %p.\n", iface);
    return compositor_commit(impl_from_ICompositorController(iface)->compositor);
}

static HRESULT WINAPI controller_EnsurePreviousCommitCompletedAsync(ICompositorController *iface, IAsyncAction **operation)
{
    struct controller *controller = impl_from_ICompositorController(iface);
    struct commit_action *action;
    HRESULT hr;

    TRACE("iface %p, operation %p.\n", iface, operation);

    if (!operation)
        return E_POINTER;
    *operation = NULL;
    if (!(action = calloc(1, sizeof(*action))))
        return E_OUTOFMEMORY;
    object_init(&action->object, &action_class, NULL);
    action->IAsyncAction_iface.lpVtbl = &action_vtbl;
    action->IAsyncInfo_iface.lpVtbl = &action_info_vtbl;
    InitializeCriticalSection(&action->cs);
    action->compositor = controller->compositor;
    ICompositor_AddRef(&action->compositor->ICompositor_iface);
    action->status = Started;

    object_AddRef(&action->object);
    if (!TrySubmitThreadpoolCallback(action_wait, action, NULL))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        object_Release(&action->object);
        object_Release(&action->object);
        return hr;
    }
    *operation = &action->IAsyncAction_iface;
    return S_OK;
}

static HRESULT WINAPI controller_add_CommitNeeded(ICompositorController *iface,
        ITypedEventHandler_CompositorController_IInspectable *handler, EventRegistrationToken *token)
{
    struct controller *controller = impl_from_ICompositorController(iface);
    struct commit_handler *entry;

    TRACE("iface %p, handler %p, token %p.\n", iface, handler, token);

    if (!handler || !token)
        return E_POINTER;
    if (!(entry = calloc(1, sizeof(*entry))))
        return E_OUTOFMEMORY;
    entry->handler = handler;
    ITypedEventHandler_CompositorController_IInspectable_AddRef(handler);
    compositor_lock(controller->compositor);
    token->value = entry->token = ++controller->next_token;
    list_add_tail(&controller->handlers, &entry->entry);
    compositor_unlock(controller->compositor);
    return S_OK;
}

static HRESULT WINAPI controller_remove_CommitNeeded(ICompositorController *iface, EventRegistrationToken token)
{
    struct controller *controller = impl_from_ICompositorController(iface);
    struct commit_handler *entry, *found = NULL;

    TRACE("iface %p, token %#I64x.\n", iface, token.value);

    compositor_lock(controller->compositor);
    LIST_FOR_EACH_ENTRY(entry, &controller->handlers, struct commit_handler, entry)
    {
        if (entry->token == token.value)
        {
            found = entry;
            list_remove(&entry->entry);
            break;
        }
    }
    compositor_unlock(controller->compositor);
    if (found)
    {
        ITypedEventHandler_CompositorController_IInspectable_Release(found->handler);
        free(found);
    }
    return S_OK;
}

static const ICompositorControllerVtbl controller_vtbl =
{
    IINSPECTABLE_ENTRIES(controller),
    controller_get_Compositor,
    controller_Commit,
    controller_EnsurePreviousCommitCompletedAsync,
    controller_add_CommitNeeded,
    controller_remove_CommitNeeded,
};

static void *controller_query(struct object *object, REFIID iid)
{
    struct controller *controller = (struct controller *)object;

    if (!iid || IsEqualGUID(iid, &IID_ICompositorController))
        return &controller->ICompositorController_iface;
    return NULL;
}

static void controller_destroy(struct object *object)
{
    struct controller *controller = (struct controller *)object;
    struct commit_handler *entry, *next;

    if (!controller->compositor)
        return;
    compositor_lock(controller->compositor);
    controller->compositor->controller = NULL;
    compositor_unlock(controller->compositor);
    LIST_FOR_EACH_ENTRY_SAFE(entry, next, &controller->handlers, struct commit_handler, entry)
    {
        ITypedEventHandler_CompositorController_IInspectable_Release(entry->handler);
        free(entry);
    }
    compositor_release(controller->compositor);
}

static const struct class_info controller_class =
    { RuntimeClass_Windows_UI_Composition_Core_CompositorController, controller_query, controller_destroy };

static HRESULT controller_create(IInspectable **instance)
{
    struct controller *controller;
    HRESULT hr;

    if (!(controller = calloc(1, sizeof(*controller))))
        return E_OUTOFMEMORY;
    object_init(&controller->object, &controller_class, NULL);
    controller->ICompositorController_iface.lpVtbl = &controller_vtbl;
    list_init(&controller->handlers);
    if (FAILED(hr = compositor_create(&controller->compositor)))
    {
        object_Release(&controller->object);
        return hr;
    }
    controller->compositor->controller = controller;
    *instance = (IInspectable *)&controller->ICompositorController_iface;
    return S_OK;
}

/* ==================== CompositionCapabilities ==================== */

struct capabilities
{
    struct object object;
    ICompositionCapabilities ICompositionCapabilities_iface;
};

DEFINE_IINSPECTABLE(capabilities, ICompositionCapabilities, struct capabilities)

/* TODO: composition effects */
static HRESULT WINAPI capabilities_AreEffectsSupported(ICompositionCapabilities *iface, boolean *result)
{
    if (!result)
        return E_POINTER;
    *result = FALSE;
    return S_OK;
}

static HRESULT WINAPI capabilities_AreEffectsFast(ICompositionCapabilities *iface, boolean *result)
{
    return capabilities_AreEffectsSupported(iface, result);
}

static HRESULT WINAPI capabilities_add_Changed(ICompositionCapabilities *iface,
        ITypedEventHandler_CompositionCapabilities_IInspectable *handler, EventRegistrationToken *token)
{
    TRACE("iface %p, handler %p, token %p.\n", iface, handler, token);
    if (!handler || !token)
        return E_POINTER;
    token->value = 1;
    return S_OK;
}

static HRESULT WINAPI capabilities_remove_Changed(ICompositionCapabilities *iface, EventRegistrationToken token)
{
    TRACE("iface %p, token %#I64x.\n", iface, token.value);
    return S_OK;
}

static const ICompositionCapabilitiesVtbl capabilities_vtbl =
{
    IINSPECTABLE_ENTRIES(capabilities),
    capabilities_AreEffectsSupported,
    capabilities_AreEffectsFast,
    capabilities_add_Changed,
    capabilities_remove_Changed,
};

static void *capabilities_query(struct object *object, REFIID iid)
{
    struct capabilities *capabilities = (struct capabilities *)object;

    if (!iid || IsEqualGUID(iid, &IID_ICompositionCapabilities))
        return &capabilities->ICompositionCapabilities_iface;
    return NULL;
}

static const struct class_info capabilities_class =
    { RuntimeClass_Windows_UI_Composition_CompositionCapabilities, capabilities_query, object_destroy_nothing, TRUE };

/* ==================== VisualInteractionSource ==================== */

/* TODO: InteractionTracker, which reads these settings */
struct interaction_source
{
    struct object object;
    IVisualInteractionSource IVisualInteractionSource_iface;
    ICompositionInteractionSource ICompositionInteractionSource_iface;
    struct visual *visual;
    boolean rails_x, rails_y;
    VisualInteractionSourceRedirectionMode redirection;
    InteractionChainingMode chaining_x, chaining_y, chaining_scale;
    InteractionSourceMode mode_x, mode_y, mode_scale;
};

DEFINE_IINSPECTABLE(interaction, IVisualInteractionSource, struct interaction_source)
DEFINE_PROPERTY(interaction, IVisualInteractionSource, IsPositionXRailsEnabled, boolean, rails_x, object.compositor)
DEFINE_PROPERTY(interaction, IVisualInteractionSource, IsPositionYRailsEnabled, boolean, rails_y, object.compositor)
DEFINE_PROPERTY(interaction, IVisualInteractionSource, ManipulationRedirectionMode, VisualInteractionSourceRedirectionMode, redirection, object.compositor)
DEFINE_PROPERTY(interaction, IVisualInteractionSource, PositionXChainingMode, InteractionChainingMode, chaining_x, object.compositor)
DEFINE_PROPERTY(interaction, IVisualInteractionSource, PositionXSourceMode, InteractionSourceMode, mode_x, object.compositor)
DEFINE_PROPERTY(interaction, IVisualInteractionSource, PositionYChainingMode, InteractionChainingMode, chaining_y, object.compositor)
DEFINE_PROPERTY(interaction, IVisualInteractionSource, PositionYSourceMode, InteractionSourceMode, mode_y, object.compositor)
DEFINE_PROPERTY(interaction, IVisualInteractionSource, ScaleChainingMode, InteractionChainingMode, chaining_scale, object.compositor)
DEFINE_PROPERTY(interaction, IVisualInteractionSource, ScaleSourceMode, InteractionSourceMode, mode_scale, object.compositor)

static HRESULT WINAPI interaction_get_Source(IVisualInteractionSource *iface, IVisual **value)
{
    if (!value)
        return E_POINTER;
    *value = &impl_from_IVisualInteractionSource(iface)->visual->IVisual_iface;
    IVisual_AddRef(*value);
    return S_OK;
}

static HRESULT WINAPI interaction_TryRedirectForManipulation(IVisualInteractionSource *iface, IPointerPoint *point)
{
    FIXME("iface %p, point %p stub!\n", iface, point);
    return E_NOTIMPL;
}

static const IVisualInteractionSourceVtbl interaction_vtbl =
{
    IINSPECTABLE_ENTRIES(interaction),
    interaction_get_IsPositionXRailsEnabled,
    interaction_put_IsPositionXRailsEnabled,
    interaction_get_IsPositionYRailsEnabled,
    interaction_put_IsPositionYRailsEnabled,
    interaction_get_ManipulationRedirectionMode,
    interaction_put_ManipulationRedirectionMode,
    interaction_get_PositionXChainingMode,
    interaction_put_PositionXChainingMode,
    interaction_get_PositionXSourceMode,
    interaction_put_PositionXSourceMode,
    interaction_get_PositionYChainingMode,
    interaction_put_PositionYChainingMode,
    interaction_get_PositionYSourceMode,
    interaction_put_PositionYSourceMode,
    interaction_get_ScaleChainingMode,
    interaction_put_ScaleChainingMode,
    interaction_get_ScaleSourceMode,
    interaction_put_ScaleSourceMode,
    interaction_get_Source,
    interaction_TryRedirectForManipulation,
};

DEFINE_IINSPECTABLE(composition_interaction, ICompositionInteractionSource, struct interaction_source)

static const ICompositionInteractionSourceVtbl composition_interaction_vtbl = { IINSPECTABLE_ENTRIES(composition_interaction) };

static void *interaction_query(struct object *object, REFIID iid)
{
    struct interaction_source *source = (struct interaction_source *)object;

    if (!iid || IsEqualGUID(iid, &IID_IVisualInteractionSource))
        return &source->IVisualInteractionSource_iface;
    if (IsEqualGUID(iid, &IID_ICompositionInteractionSource))
        return &source->ICompositionInteractionSource_iface;
    return NULL;
}

static void interaction_destroy(struct object *object)
{
    object_Release(&((struct interaction_source *)object)->visual->object);
}

static const struct class_info interaction_class =
    { RuntimeClass_Windows_UI_Composition_Interactions_VisualInteractionSource, interaction_query, interaction_destroy };

/* ==================== Activation factories ==================== */

struct factory
{
    struct object object;
    IActivationFactory IActivationFactory_iface;
    ICompositionCapabilitiesStatics ICompositionCapabilitiesStatics_iface;
    IVisualInteractionSourceStatics IVisualInteractionSourceStatics_iface;
};

static const struct class_info factory_classes[4];

DEFINE_IINSPECTABLE(factory, IActivationFactory, struct factory)

static HRESULT WINAPI factory_ActivateInstance(IActivationFactory *iface, IInspectable **instance)
{
    const struct class_info *class = impl_from_IActivationFactory(iface)->object.class;
    struct compositor *compositor;
    HRESULT hr;

    TRACE("iface %p, instance %p.\n", iface, instance);

    if (!instance)
        return E_POINTER;
    *instance = NULL;
    if (class == &factory_classes[0])
        return controller_create(instance);
    if (class != &factory_classes[3])
        return E_NOTIMPL;
    if (FAILED(hr = compositor_create(&compositor)))
        return hr;
    compositor->commits_itself = TRUE;
    *instance = (IInspectable *)&compositor->ICompositor_iface;
    return S_OK;
}

static const IActivationFactoryVtbl factory_vtbl =
{
    IINSPECTABLE_ENTRIES(factory),
    factory_ActivateInstance,
};

DEFINE_IINSPECTABLE(capabilities_statics, ICompositionCapabilitiesStatics, struct factory)

static HRESULT WINAPI capabilities_statics_GetForCurrentView(ICompositionCapabilitiesStatics *iface, ICompositionCapabilities **result)
{
    struct capabilities *capabilities;

    TRACE("iface %p, result %p.\n", iface, result);

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (!(capabilities = calloc(1, sizeof(*capabilities))))
        return E_OUTOFMEMORY;
    object_init(&capabilities->object, &capabilities_class, NULL);
    capabilities->ICompositionCapabilities_iface.lpVtbl = &capabilities_vtbl;
    *result = &capabilities->ICompositionCapabilities_iface;
    return S_OK;
}

static const ICompositionCapabilitiesStaticsVtbl capabilities_statics_vtbl =
{
    IINSPECTABLE_ENTRIES(capabilities_statics),
    capabilities_statics_GetForCurrentView,
};

DEFINE_IINSPECTABLE(interaction_statics, IVisualInteractionSourceStatics, struct factory)

static HRESULT WINAPI interaction_statics_Create(IVisualInteractionSourceStatics *iface, IVisual *visual, IVisualInteractionSource **result)
{
    struct interaction_source *source;

    TRACE("iface %p, visual %p, result %p.\n", iface, visual, result);

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (!visual || visual->lpVtbl != &visual_vtbl)
        return E_INVALIDARG;
    if (!(source = calloc(1, sizeof(*source))))
        return E_OUTOFMEMORY;
    source->visual = impl_from_IVisual(visual);
    IVisual_AddRef(visual);
    object_init(&source->object, &interaction_class, source->visual->object.compositor);
    source->IVisualInteractionSource_iface.lpVtbl = &interaction_vtbl;
    source->ICompositionInteractionSource_iface.lpVtbl = &composition_interaction_vtbl;
    source->rails_x = source->rails_y = TRUE;
    *result = &source->IVisualInteractionSource_iface;
    return S_OK;
}

static const IVisualInteractionSourceStaticsVtbl interaction_statics_vtbl =
{
    IINSPECTABLE_ENTRIES(interaction_statics),
    interaction_statics_Create,
};

static void *factory_query(struct object *object, REFIID iid)
{
    struct factory *factory = (struct factory *)object;

    if (!iid || IsEqualGUID(iid, &IID_IActivationFactory))
        return &factory->IActivationFactory_iface;
    if (object->class == &factory_classes[1] && IsEqualGUID(iid, &IID_ICompositionCapabilitiesStatics))
        return &factory->ICompositionCapabilitiesStatics_iface;
    if (object->class == &factory_classes[2] && IsEqualGUID(iid, &IID_IVisualInteractionSourceStatics))
        return &factory->IVisualInteractionSourceStatics_iface;
    return NULL;
}

static const struct class_info factory_classes[4] =
{
    { RuntimeClass_Windows_UI_Composition_Core_CompositorController, factory_query, object_destroy_nothing, TRUE },
    { RuntimeClass_Windows_UI_Composition_CompositionCapabilities, factory_query, object_destroy_nothing, TRUE },
    { RuntimeClass_Windows_UI_Composition_Interactions_VisualInteractionSource, factory_query, object_destroy_nothing, TRUE },
    { RuntimeClass_Windows_UI_Composition_Compositor, factory_query, object_destroy_nothing, TRUE },
};

HRESULT WINAPI DllGetActivationFactory(HSTRING classid, IActivationFactory **out)
{
    const WCHAR *name = WindowsGetStringRawBuffer(classid, NULL);
    struct factory *factory;
    UINT i;

    TRACE("classid %s, out %p.\n", debugstr_hstring(classid), out);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    for (i = 0; i < ARRAY_SIZE(factory_classes) && wcscmp(name, factory_classes[i].name); ++i) {}
    if (i == ARRAY_SIZE(factory_classes))
        return CLASS_E_CLASSNOTAVAILABLE;
    if (!(factory = calloc(1, sizeof(*factory))))
        return E_OUTOFMEMORY;
    object_init(&factory->object, &factory_classes[i], NULL);
    factory->IActivationFactory_iface.lpVtbl = &factory_vtbl;
    factory->ICompositionCapabilitiesStatics_iface.lpVtbl = &capabilities_statics_vtbl;
    factory->IVisualInteractionSourceStatics_iface.lpVtbl = &interaction_statics_vtbl;
    *out = &factory->IActivationFactory_iface;
    return S_OK;
}
