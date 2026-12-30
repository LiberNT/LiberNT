/*
 * PROJECT:     LiberNT Direct2D
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Interfaces Direct2D shares with the compositor of the Windows App SDK
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

/* The names and the order of the methods come from the public symbols of d2d1.dll, the IIDs from the calls of dwmcorei.dll */

#ifndef __D2D1_COMPOSITOR_H
#define __D2D1_COMPOSITOR_H

typedef struct ID2D1PrivateFactory ID2D1PrivateFactory;
typedef struct ID2D1PrivateDevice ID2D1PrivateDevice;
typedef struct ID2D1PrivateCompositorDeviceContext ID2D1PrivateCompositorDeviceContext;
typedef struct ID2D1PrivateCompositorRenderer ID2D1PrivateCompositorRenderer;

#define D2D_COM_METHODS(type) \
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(type *iface, REFIID iid, void **out); \
    ULONG (STDMETHODCALLTYPE *AddRef)(type *iface); \
    ULONG (STDMETHODCALLTYPE *Release)(type *iface);

struct ID2D1PrivateFactoryVtbl
{
    D2D_COM_METHODS(ID2D1PrivateFactory)
    HRESULT (STDMETHODCALLTYPE *CreateGeometryFromRectangles)(ID2D1PrivateFactory *iface, const RECT *rects,
            UINT32 count, ID2D1Geometry **geometry);
    HRESULT (STDMETHODCALLTYPE *CreateCombinedGeometry)(ID2D1PrivateFactory *iface, D2D1_COMBINE_MODE mode,
            ID2D1Geometry *geometry1, const D2D1_MATRIX_3X2_F *transform1, ID2D1Geometry *geometry2,
            const D2D1_MATRIX_3X2_F *transform2, float tolerance, ID2D1Geometry **geometry);
    HRESULT (STDMETHODCALLTYPE *GenerateGradientPixels)(ID2D1PrivateFactory *iface, const D2D1_GRADIENT_STOP *stops,
            UINT32 stop_count, UINT32 usage, D2D1_COLOR_SPACE pre_interpolation, D2D1_COLOR_SPACE interpolation,
            D2D1_COLOR_SPACE post_interpolation, D2D1_EXTEND_MODE extend_mode,
            D2D1_COLOR_INTERPOLATION_MODE interpolation_mode, DXGI_FORMAT format, void *pixels, UINT32 size);
    void (STDMETHODCALLTYPE *ControlOfferReclaim)(ID2D1PrivateFactory *iface, BOOL enable);
    void (STDMETHODCALLTYPE *SetFastStrokeTessellatorEnabled)(ID2D1PrivateFactory *iface, BOOL enable);
    void (STDMETHODCALLTYPE *SetDpiDependentOptimizationsEnabled)(ID2D1PrivateFactory *iface, BOOL enable);
    void (STDMETHODCALLTYPE *SetVisualVerificationTestFeatures)(ID2D1PrivateFactory *iface, BOOL enable1, BOOL enable2,
            float value);
    HRESULT (STDMETHODCALLTYPE *RegisterParameterizedEffect)(ID2D1PrivateFactory *iface, REFGUID id, const BYTE *data,
            UINT32 size);
    void (STDMETHODCALLTYPE *SetInternalDeviceCreationFlags)(ID2D1PrivateFactory *iface, UINT32 flags);
    UINT32 (STDMETHODCALLTYPE *GetInternalDeviceCreationFlags)(ID2D1PrivateFactory *iface);
    void (STDMETHODCALLTYPE *SetEtwEnableBits)(ID2D1PrivateFactory *iface, UINT32 bits);
    UINT32 (STDMETHODCALLTYPE *GetEtwEnableBits)(ID2D1PrivateFactory *iface);
    HRESULT (STDMETHODCALLTYPE *CreatePrivateDevice)(ID2D1PrivateFactory *iface, UINT32 options,
            IDXGIDevice *dxgi_device, ID2D1PrivateDevice **device);
    UINT32 (STDMETHODCALLTYPE *GetDXGIFormatSize)(ID2D1PrivateFactory *iface, DXGI_FORMAT format);
    void (STDMETHODCALLTYPE *DrawText)(ID2D1PrivateFactory *iface, ID2D1RenderTarget *target, const WCHAR *text,
            UINT32 length, IDWriteTextFormat *format, const D2D1_RECT_F *rect, ID2D1Brush *brush, IUnknown *glyph_style,
            UINT32 palette, D2D1_DRAW_TEXT_OPTIONS options, DWRITE_MEASURING_MODE measuring_mode);
    void (STDMETHODCALLTYPE *DrawTextLayout)(ID2D1PrivateFactory *iface, ID2D1RenderTarget *target, D2D1_POINT_2F origin,
            IDWriteTextLayout *layout, ID2D1Brush *brush, IUnknown *glyph_style, UINT32 palette,
            D2D1_DRAW_TEXT_OPTIONS options);
    void (STDMETHODCALLTYPE *EnterLock)(ID2D1PrivateFactory *iface);
    void (STDMETHODCALLTYPE *LeaveLock)(ID2D1PrivateFactory *iface);
    BOOL (STDMETHODCALLTYPE *IsOwnedByCurrentThreadInternal)(ID2D1PrivateFactory *iface);
};

struct ID2D1PrivateDeviceVtbl
{
    D2D_COM_METHODS(ID2D1PrivateDevice)
    void (STDMETHODCALLTYPE *GetResourceUsage)(ID2D1PrivateDevice *iface, void *usage);
    void (STDMETHODCALLTYPE *FlushD3DDevice)(ID2D1PrivateDevice *iface);
    void (STDMETHODCALLTYPE *ClearResources)(ID2D1PrivateDevice *iface, UINT32 msec_since_use, UINT64 size, BOOL *more);
    void (STDMETHODCALLTYPE *ClearProtectedResources)(ID2D1PrivateDevice *iface);
    HRESULT (STDMETHODCALLTYPE *CreateDepthBuffer)(ID2D1PrivateDevice *iface, D2D1_SIZE_U size, BOOL flag,
            IUnknown **buffer);
    void (STDMETHODCALLTYPE *SetMapDefaultTextureEnabled)(ID2D1PrivateDevice *iface, BOOL enable);
    void (STDMETHODCALLTYPE *LogEncodeEvent)(ID2D1PrivateDevice *iface, UINT32 event, ID2D1Image *image, RECT rect);
    void (STDMETHODCALLTYPE *SetPrivateDxgiFormatSupportOverrides)(ID2D1PrivateDevice *iface, const DXGI_FORMAT *formats,
            const UINT32 *support, UINT32 count);
    UINT32 (STDMETHODCALLTYPE *GetPrivateDeviceOptions)(ID2D1PrivateDevice *iface);
    void (STDMETHODCALLTYPE *SetPixelCountingThreshold)(ID2D1PrivateDevice *iface, const UINT32 *threshold);
    HRESULT (STDMETHODCALLTYPE *CreateResourceWeakReference)(ID2D1PrivateDevice *iface, ID2D1Resource *resource,
            IUnknown **reference);
};

struct ID2D1PrivateCompositorDeviceContextVtbl
{
    D2D_COM_METHODS(ID2D1PrivateCompositorDeviceContext)
    HRESULT (STDMETHODCALLTYPE *CreateCompositorCommandList)(ID2D1PrivateCompositorDeviceContext *iface,
            IUnknown *vertices, IUnknown *indices, ID2D1Bitmap **bitmaps1, UINT32 count1, ID2D1Bitmap **bitmaps2,
            UINT32 count2, IUnknown **properties, UINT32 property_count, IUnknown **list);
    void (STDMETHODCALLTYPE *DrawCompositorCommandList)(ID2D1PrivateCompositorDeviceContext *iface, IUnknown *list,
            float opacity, const D2D1_MATRIX_4X4_F *transform, UINT32 options, UINT32 count);
    HRESULT (STDMETHODCALLTYPE *CreatePrimitiveProperties)(ID2D1PrivateCompositorDeviceContext *iface,
            IUnknown **properties);
    void (STDMETHODCALLTYPE *SetPrimitiveColor)(ID2D1PrivateCompositorDeviceContext *iface, IUnknown *properties,
            const D2D1_COLOR_F *color);
    void (STDMETHODCALLTYPE *SetTargetAndDepthBuffer)(ID2D1PrivateCompositorDeviceContext *iface, ID2D1Image *target,
            IUnknown *depth_buffer);
    void (STDMETHODCALLTYPE *GetDepthBuffer)(ID2D1PrivateCompositorDeviceContext *iface, IUnknown **depth_buffer);
    void (STDMETHODCALLTYPE *SetGuardRect)(ID2D1PrivateCompositorDeviceContext *iface, ID2D1Bitmap *bitmap,
            const RECT *rect);
    void (STDMETHODCALLTYPE *SetPrimitiveClip)(ID2D1PrivateCompositorDeviceContext *iface, const D2D1_RECT_F *rect,
            D2D1_ANTIALIAS_MODE mode);
    void (STDMETHODCALLTYPE *QueryBatchingState)(ID2D1PrivateCompositorDeviceContext *iface, void *state);
    HRESULT (STDMETHODCALLTYPE *CreateSharedAtlasBitmap)(ID2D1PrivateCompositorDeviceContext *iface,
            ID2D1Bitmap1 *atlas, const D2D1_BITMAP_PROPERTIES1 *desc, ID2D1Bitmap1 **bitmap);
    HRESULT (STDMETHODCALLTYPE *PresentDWM)(ID2D1PrivateCompositorDeviceContext *iface, IUnknown *swapchain,
            UINT32 interval, UINT32 flags, const RECT *dirty, UINT32 dirty_count, const void *scroll, UINT32 scroll_count,
            IDXGIResource *resource, UINT32 present_flags);
    HRESULT (STDMETHODCALLTYPE *PresentMultiplaneOverlay)(ID2D1PrivateCompositorDeviceContext *iface, IUnknown *swapchain,
            UINT32 interval, UINT32 flags, UINT32 metadata_type, const void *metadata, const void *planes,
            UINT32 plane_count);
    void (STDMETHODCALLTYPE *DrawCompositorPrimitives)(ID2D1PrivateCompositorDeviceContext *iface,
            ID2D1PrivateCompositorRenderer *renderer);
    HRESULT (STDMETHODCALLTYPE *CreateCompositorCommandListWithBounds)(ID2D1PrivateCompositorDeviceContext *iface,
            IUnknown *vertices, IUnknown *indices, ID2D1Bitmap **bitmaps1, UINT32 count1, ID2D1Bitmap **bitmaps2,
            UINT32 count2, IUnknown **properties, UINT32 property_count, const D2D1_RECT_F *bounds, IUnknown **list);
    void (STDMETHODCALLTYPE *SetInkRenderingHint)(ID2D1PrivateCompositorDeviceContext *iface, UINT32 hint);
    UINT32 (STDMETHODCALLTYPE *GetInkRenderingHint)(ID2D1PrivateCompositorDeviceContext *iface);
    HRESULT (STDMETHODCALLTYPE *SignalFence)(ID2D1PrivateCompositorDeviceContext *iface, IUnknown *fence, UINT64 value);
};

/* Implemented by the compositor */
struct ID2D1PrivateCompositorRendererVtbl
{
    D2D_COM_METHODS(ID2D1PrivateCompositorRenderer)
    HRESULT (STDMETHODCALLTYPE *Render)(ID2D1PrivateCompositorRenderer *iface);
};

struct ID2D1PrivateFactory { const struct ID2D1PrivateFactoryVtbl *lpVtbl; };
struct ID2D1PrivateDevice { const struct ID2D1PrivateDeviceVtbl *lpVtbl; };
struct ID2D1PrivateCompositorDeviceContext { const struct ID2D1PrivateCompositorDeviceContextVtbl *lpVtbl; };
struct ID2D1PrivateCompositorRenderer { const struct ID2D1PrivateCompositorRendererVtbl *lpVtbl; };

extern const GUID IID_ID2D1PrivateFactory;
extern const GUID IID_ID2D1PrivateDevice;
extern const GUID IID_ID2D1PrivateCompositorDeviceContext;

extern const struct ID2D1PrivateFactoryVtbl d2d_private_factory_vtbl;
extern const struct ID2D1PrivateDeviceVtbl d2d_private_device_vtbl;
extern const struct ID2D1PrivateCompositorDeviceContextVtbl d2d_compositor_context_vtbl;

/* Primitives that wait until the next flush or draw, with the clip they were added under */
struct d2d_compositor_primitives
{
    ID2D1PrivateCompositorRenderer *renderer;
    D2D1_RECT_F clip;
    BOOL clipped;
};

/* What a device context keeps for the compositor */
struct d2d_compositor_state
{
    struct d2d_compositor_primitives *renderers;
    size_t renderer_count, renderers_size;
    D2D1_RECT_F clip;
    BOOL clipped;
};

struct d2d_device_context;

HRESULT d2d_device_context_render_compositor(struct d2d_device_context *context);
void d2d_device_context_discard_compositor(struct d2d_device_context *context);
void d2d_device_context_clip_to_compositor(const struct d2d_device_context *context, D3D11_RECT *rect);

#endif
