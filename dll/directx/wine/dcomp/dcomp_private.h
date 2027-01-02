/*
 * PROJECT:     LiberNT DirectComposition
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DirectComposition interface declarations aligned with Win11 dcomp.idl
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 *              Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#pragma once

#include <objbase.h>
#include <dxgi1_2.h>

typedef struct IDCompositionAnimation IDCompositionAnimation;
typedef struct IDCompositionClip IDCompositionClip;
typedef struct IDCompositionEffect IDCompositionEffect;
typedef struct IDCompositionSurface IDCompositionSurface;
typedef struct IDCompositionVirtualSurface IDCompositionVirtualSurface;
typedef struct IDCompositionTransform IDCompositionTransform;
typedef struct IDCompositionTransform3D IDCompositionTransform3D;
typedef struct IDCompositionTranslateTransform IDCompositionTranslateTransform;
typedef struct IDCompositionScaleTransform IDCompositionScaleTransform;
typedef struct IDCompositionRotateTransform IDCompositionRotateTransform;
typedef struct IDCompositionSkewTransform IDCompositionSkewTransform;
typedef struct IDCompositionMatrixTransform IDCompositionMatrixTransform;
typedef struct IDCompositionTranslateTransform3D IDCompositionTranslateTransform3D;
typedef struct IDCompositionScaleTransform3D IDCompositionScaleTransform3D;
typedef struct IDCompositionRotateTransform3D IDCompositionRotateTransform3D;
typedef struct IDCompositionMatrixTransform3D IDCompositionMatrixTransform3D;
typedef struct IDCompositionEffectGroup IDCompositionEffectGroup;
typedef struct IDCompositionRectangleClip IDCompositionRectangleClip;
typedef struct IDCompositionVisual IDCompositionVisual;
typedef struct IDCompositionTarget IDCompositionTarget;
typedef struct IDCompositionDevice IDCompositionDevice;
typedef struct IDCompositionDevice3 IDCompositionDevice3;
typedef struct IDCompositionDesktopDevice IDCompositionDesktopDevice;

typedef IDCompositionDevice3 IDCompositionDevice2;

typedef struct IDCompositionAnimationVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionAnimation *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionAnimation *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *Reset)(IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetAbsoluteBeginTime)(IDCompositionAnimation *, LARGE_INTEGER);
    HRESULT (STDMETHODCALLTYPE *AddCubic)(IDCompositionAnimation *, double, float, float, float, float);
    HRESULT (STDMETHODCALLTYPE *AddSinusoidal)(IDCompositionAnimation *, double, float, float, float, float);
    HRESULT (STDMETHODCALLTYPE *AddRepeat)(IDCompositionAnimation *, double, double);
    HRESULT (STDMETHODCALLTYPE *End)(IDCompositionAnimation *, double, float);
} IDCompositionAnimationVtbl;

struct IDCompositionAnimation
{
    const IDCompositionAnimationVtbl *lpVtbl;
};

typedef struct IDCompositionVisualVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionVisual *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionVisual *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionVisual *);
    HRESULT (STDMETHODCALLTYPE *SetOffsetXAnimation)(IDCompositionVisual *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetOffsetX)(IDCompositionVisual *, float);
    HRESULT (STDMETHODCALLTYPE *SetOffsetYAnimation)(IDCompositionVisual *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetOffsetY)(IDCompositionVisual *, float);
    HRESULT (STDMETHODCALLTYPE *SetTransformObject)(IDCompositionVisual *, IDCompositionTransform *);
    HRESULT (STDMETHODCALLTYPE *SetTransform)(IDCompositionVisual *, const void *);
    HRESULT (STDMETHODCALLTYPE *SetTransformParent)(IDCompositionVisual *, IDCompositionVisual *);
    HRESULT (STDMETHODCALLTYPE *SetEffect)(IDCompositionVisual *, IDCompositionEffect *);
    HRESULT (STDMETHODCALLTYPE *SetBitmapInterpolationMode)(IDCompositionVisual *, UINT);
    HRESULT (STDMETHODCALLTYPE *SetBorderMode)(IDCompositionVisual *, UINT);
    HRESULT (STDMETHODCALLTYPE *SetClipObject)(IDCompositionVisual *, IDCompositionClip *);
    HRESULT (STDMETHODCALLTYPE *SetClip)(IDCompositionVisual *, const void *);
    HRESULT (STDMETHODCALLTYPE *SetContent)(IDCompositionVisual *, IUnknown *);
    HRESULT (STDMETHODCALLTYPE *AddVisual)(IDCompositionVisual *, IDCompositionVisual *, BOOL, IDCompositionVisual *);
    HRESULT (STDMETHODCALLTYPE *RemoveVisual)(IDCompositionVisual *, IDCompositionVisual *);
    HRESULT (STDMETHODCALLTYPE *RemoveAllVisuals)(IDCompositionVisual *);
    HRESULT (STDMETHODCALLTYPE *SetCompositeMode)(IDCompositionVisual *, UINT);
    /* IDCompositionVisual2 */
    HRESULT (STDMETHODCALLTYPE *SetOpacityMode)(IDCompositionVisual *, UINT);
    HRESULT (STDMETHODCALLTYPE *SetBackFaceVisibility)(IDCompositionVisual *, UINT);
    /* IDCompositionVisualDebug */
    HRESULT (STDMETHODCALLTYPE *EnableHeatMap)(IDCompositionVisual *, const void *);
    HRESULT (STDMETHODCALLTYPE *DisableHeatMap)(IDCompositionVisual *);
    HRESULT (STDMETHODCALLTYPE *EnableRedrawRegions)(IDCompositionVisual *);
    HRESULT (STDMETHODCALLTYPE *DisableRedrawRegions)(IDCompositionVisual *);
    /* IDCompositionVisual3 */
    HRESULT (STDMETHODCALLTYPE *SetDepthMode)(IDCompositionVisual *, UINT);
    HRESULT (STDMETHODCALLTYPE *SetOffsetZAnimation)(IDCompositionVisual *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetOffsetZ)(IDCompositionVisual *, float);
    HRESULT (STDMETHODCALLTYPE *SetOpacityAnimation)(IDCompositionVisual *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetOpacity)(IDCompositionVisual *, float);
    HRESULT (STDMETHODCALLTYPE *SetTransform3DObject)(IDCompositionVisual *, IDCompositionTransform3D *);
    HRESULT (STDMETHODCALLTYPE *SetTransform4x4)(IDCompositionVisual *, const void *);
    HRESULT (STDMETHODCALLTYPE *SetVisible)(IDCompositionVisual *, BOOL);
    /* private part, the order is that of Windows 11 */
    HRESULT (STDMETHODCALLTYPE *SetTransformMode)(IDCompositionVisual *iface, UINT mode);
    HRESULT (STDMETHODCALLTYPE *SetInput)(IDCompositionVisual *iface, HANDLE sink);
    HRESULT (STDMETHODCALLTYPE *SetWidth)(IDCompositionVisual *iface, float width);
    HRESULT (STDMETHODCALLTYPE *SetHeight)(IDCompositionVisual *iface, float height);
    HRESULT (STDMETHODCALLTYPE *SetRelativeOffsetX)(IDCompositionVisual *iface, float offset);
    HRESULT (STDMETHODCALLTYPE *SetRelativeOffsetY)(IDCompositionVisual *iface, float offset);
    HRESULT (STDMETHODCALLTYPE *SetRelativeWidth)(IDCompositionVisual *iface, float width);
    HRESULT (STDMETHODCALLTYPE *SetRelativeHeight)(IDCompositionVisual *iface, float height);
    HRESULT (STDMETHODCALLTYPE *SetInteraction)(IDCompositionVisual *iface, IUnknown *interaction);
    HRESULT (STDMETHODCALLTYPE *SetTransparentForInput)(IDCompositionVisual *iface, BOOL transparent);
    HRESULT (STDMETHODCALLTYPE *SetRasterizationScaleOverride)(IDCompositionVisual *iface, float scale);
    HRESULT (STDMETHODCALLTYPE *Reserved45)(IDCompositionVisual *iface);
    HRESULT (STDMETHODCALLTYPE *Reserved46)(IDCompositionVisual *iface);
    HRESULT (STDMETHODCALLTYPE *EnablePixelSnapping)(IDCompositionVisual *iface, BOOL enable);
    HRESULT (STDMETHODCALLTYPE *ProtectContents)(IDCompositionVisual *iface, BOOL protect);
    HRESULT (STDMETHODCALLTYPE *RedirectMouseToHwnd)(IDCompositionVisual *iface, HWND window, ULONG a, ULONG b);
    HRESULT (STDMETHODCALLTYPE *SetTransformParent2)(IDCompositionVisual *iface, IDCompositionVisual *visual);
} IDCompositionVisualVtbl;

struct IDCompositionVisual
{
    const IDCompositionVisualVtbl *lpVtbl;
};

typedef struct IDCompositionRectangleClipVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionRectangleClip *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionRectangleClip *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionRectangleClip *);
    HRESULT (STDMETHODCALLTYPE *SetLeftAnimation)(IDCompositionRectangleClip *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetLeft)(IDCompositionRectangleClip *, float);
    HRESULT (STDMETHODCALLTYPE *SetTopAnimation)(IDCompositionRectangleClip *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetTop)(IDCompositionRectangleClip *, float);
    HRESULT (STDMETHODCALLTYPE *SetRightAnimation)(IDCompositionRectangleClip *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetRight)(IDCompositionRectangleClip *, float);
    HRESULT (STDMETHODCALLTYPE *SetBottomAnimation)(IDCompositionRectangleClip *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetBottom)(IDCompositionRectangleClip *, float);
    HRESULT (STDMETHODCALLTYPE *SetTopLeftRadiusXAnimation)(IDCompositionRectangleClip *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetTopLeftRadiusX)(IDCompositionRectangleClip *, float);
    HRESULT (STDMETHODCALLTYPE *SetTopLeftRadiusYAnimation)(IDCompositionRectangleClip *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetTopLeftRadiusY)(IDCompositionRectangleClip *, float);
    HRESULT (STDMETHODCALLTYPE *SetTopRightRadiusXAnimation)(IDCompositionRectangleClip *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetTopRightRadiusX)(IDCompositionRectangleClip *, float);
    HRESULT (STDMETHODCALLTYPE *SetTopRightRadiusYAnimation)(IDCompositionRectangleClip *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetTopRightRadiusY)(IDCompositionRectangleClip *, float);
    HRESULT (STDMETHODCALLTYPE *SetBottomLeftRadiusXAnimation)(IDCompositionRectangleClip *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetBottomLeftRadiusX)(IDCompositionRectangleClip *, float);
    HRESULT (STDMETHODCALLTYPE *SetBottomLeftRadiusYAnimation)(IDCompositionRectangleClip *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetBottomLeftRadiusY)(IDCompositionRectangleClip *, float);
    HRESULT (STDMETHODCALLTYPE *SetBottomRightRadiusXAnimation)(IDCompositionRectangleClip *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetBottomRightRadiusX)(IDCompositionRectangleClip *, float);
    HRESULT (STDMETHODCALLTYPE *SetBottomRightRadiusYAnimation)(IDCompositionRectangleClip *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetBottomRightRadiusY)(IDCompositionRectangleClip *, float);
} IDCompositionRectangleClipVtbl;

struct IDCompositionRectangleClip
{
    const IDCompositionRectangleClipVtbl *lpVtbl;
};

typedef struct IDCompositionTranslateTransformVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionTranslateTransform *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionTranslateTransform *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionTranslateTransform *);
    HRESULT (STDMETHODCALLTYPE *SetOffsetXAnimation)(IDCompositionTranslateTransform *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetOffsetX)(IDCompositionTranslateTransform *, float);
    HRESULT (STDMETHODCALLTYPE *SetOffsetYAnimation)(IDCompositionTranslateTransform *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetOffsetY)(IDCompositionTranslateTransform *, float);
} IDCompositionTranslateTransformVtbl;

struct IDCompositionTranslateTransform
{
    const IDCompositionTranslateTransformVtbl *lpVtbl;
};

typedef struct IDCompositionScaleTransformVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionScaleTransform *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionScaleTransform *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionScaleTransform *);
    HRESULT (STDMETHODCALLTYPE *SetScaleXAnimation)(IDCompositionScaleTransform *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetScaleX)(IDCompositionScaleTransform *, float);
    HRESULT (STDMETHODCALLTYPE *SetScaleYAnimation)(IDCompositionScaleTransform *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetScaleY)(IDCompositionScaleTransform *, float);
    HRESULT (STDMETHODCALLTYPE *SetCenterXAnimation)(IDCompositionScaleTransform *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetCenterX)(IDCompositionScaleTransform *, float);
    HRESULT (STDMETHODCALLTYPE *SetCenterYAnimation)(IDCompositionScaleTransform *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetCenterY)(IDCompositionScaleTransform *, float);
} IDCompositionScaleTransformVtbl;

struct IDCompositionScaleTransform
{
    const IDCompositionScaleTransformVtbl *lpVtbl;
};

typedef struct IDCompositionRotateTransformVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionRotateTransform *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionRotateTransform *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionRotateTransform *);
    HRESULT (STDMETHODCALLTYPE *SetAngleAnimation)(IDCompositionRotateTransform *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetAngle)(IDCompositionRotateTransform *, float);
    HRESULT (STDMETHODCALLTYPE *SetCenterXAnimation)(IDCompositionRotateTransform *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetCenterX)(IDCompositionRotateTransform *, float);
    HRESULT (STDMETHODCALLTYPE *SetCenterYAnimation)(IDCompositionRotateTransform *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetCenterY)(IDCompositionRotateTransform *, float);
} IDCompositionRotateTransformVtbl;

struct IDCompositionRotateTransform
{
    const IDCompositionRotateTransformVtbl *lpVtbl;
};

typedef struct IDCompositionSkewTransformVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionSkewTransform *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionSkewTransform *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionSkewTransform *);
    HRESULT (STDMETHODCALLTYPE *SetAngleXAnimation)(IDCompositionSkewTransform *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetAngleX)(IDCompositionSkewTransform *, float);
    HRESULT (STDMETHODCALLTYPE *SetAngleYAnimation)(IDCompositionSkewTransform *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetAngleY)(IDCompositionSkewTransform *, float);
    HRESULT (STDMETHODCALLTYPE *SetCenterXAnimation)(IDCompositionSkewTransform *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetCenterX)(IDCompositionSkewTransform *, float);
    HRESULT (STDMETHODCALLTYPE *SetCenterYAnimation)(IDCompositionSkewTransform *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetCenterY)(IDCompositionSkewTransform *, float);
} IDCompositionSkewTransformVtbl;

struct IDCompositionSkewTransform
{
    const IDCompositionSkewTransformVtbl *lpVtbl;
};

typedef struct IDCompositionMatrixTransformVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionMatrixTransform *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionMatrixTransform *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionMatrixTransform *);
    HRESULT (STDMETHODCALLTYPE *SetMatrix)(IDCompositionMatrixTransform *, const void *);
    HRESULT (STDMETHODCALLTYPE *SetMatrixElementAnimation)(IDCompositionMatrixTransform *, int, int, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetMatrixElement)(IDCompositionMatrixTransform *, int, int, float);
} IDCompositionMatrixTransformVtbl;

struct IDCompositionMatrixTransform
{
    const IDCompositionMatrixTransformVtbl *lpVtbl;
};

typedef struct IDCompositionMatrixTransform3DVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionMatrixTransform3D *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionMatrixTransform3D *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionMatrixTransform3D *);
    HRESULT (STDMETHODCALLTYPE *SetMatrix)(IDCompositionMatrixTransform3D *, const void *);
    HRESULT (STDMETHODCALLTYPE *SetMatrixElementAnimation)(IDCompositionMatrixTransform3D *, int, int, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetMatrixElement)(IDCompositionMatrixTransform3D *, int, int, float);
} IDCompositionMatrixTransform3DVtbl;

struct IDCompositionMatrixTransform3D
{
    const IDCompositionMatrixTransform3DVtbl *lpVtbl;
};

typedef struct IDCompositionEffectGroupVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionEffectGroup *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionEffectGroup *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionEffectGroup *);
    HRESULT (STDMETHODCALLTYPE *SetOpacityAnimation)(IDCompositionEffectGroup *, IDCompositionAnimation *);
    HRESULT (STDMETHODCALLTYPE *SetOpacity)(IDCompositionEffectGroup *, float);
    HRESULT (STDMETHODCALLTYPE *SetTransform3D)(IDCompositionEffectGroup *, IDCompositionTransform3D *);
} IDCompositionEffectGroupVtbl;

struct IDCompositionEffectGroup
{
    const IDCompositionEffectGroupVtbl *lpVtbl;
};

typedef struct IDCompositionTargetVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionTarget *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionTarget *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionTarget *);
    HRESULT (STDMETHODCALLTYPE *SetRoot)(IDCompositionTarget *, IDCompositionVisual *);
} IDCompositionTargetVtbl;

struct IDCompositionTarget
{
    const IDCompositionTargetVtbl *lpVtbl;
};

typedef struct IDCompositionSurfaceVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionSurface *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionSurface *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionSurface *);
    HRESULT (STDMETHODCALLTYPE *BeginDraw)(IDCompositionSurface *, const RECT *, REFIID, void **, POINT *);
    HRESULT (STDMETHODCALLTYPE *EndDraw)(IDCompositionSurface *);
    HRESULT (STDMETHODCALLTYPE *SuspendDraw)(IDCompositionSurface *);
    HRESULT (STDMETHODCALLTYPE *ResumeDraw)(IDCompositionSurface *);
    HRESULT (STDMETHODCALLTYPE *Scroll)(IDCompositionSurface *, const RECT *, const RECT *, int, int);
} IDCompositionSurfaceVtbl;

struct IDCompositionSurface
{
    const IDCompositionSurfaceVtbl *lpVtbl;
};

typedef struct IDCompositionSurfaceFactory
{
    const struct IDCompositionSurfaceFactoryVtbl *lpVtbl;
} IDCompositionSurfaceFactory;

struct IDCompositionSurfaceFactoryVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionSurfaceFactory *iface, REFIID iid, void **out);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionSurfaceFactory *iface);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionSurfaceFactory *iface);
    HRESULT (STDMETHODCALLTYPE *CreateSurface)(IDCompositionSurfaceFactory *iface, UINT width, UINT height,
            DXGI_FORMAT format, DXGI_ALPHA_MODE alpha_mode, IDCompositionSurface **out);
    HRESULT (STDMETHODCALLTYPE *CreateVirtualSurface)(IDCompositionSurfaceFactory *iface, UINT width, UINT height,
            DXGI_FORMAT format, DXGI_ALPHA_MODE alpha_mode, IDCompositionVirtualSurface **out);
};

typedef struct IDCompositionDeviceVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionDevice *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionDevice *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionDevice *);
    HRESULT (STDMETHODCALLTYPE *Commit)(IDCompositionDevice *);
    HRESULT (STDMETHODCALLTYPE *WaitForCommitCompletion)(IDCompositionDevice *);
    HRESULT (STDMETHODCALLTYPE *GetFrameStatistics)(IDCompositionDevice *, void *);
    HRESULT (STDMETHODCALLTYPE *CreateTargetForHwnd)(IDCompositionDevice *, HWND, BOOL, IDCompositionTarget **);
    HRESULT (STDMETHODCALLTYPE *CreateVisual)(IDCompositionDevice *, IDCompositionVisual **);
    HRESULT (STDMETHODCALLTYPE *CreateSurface)(IDCompositionDevice *, UINT, UINT, DXGI_FORMAT, DXGI_ALPHA_MODE, IDCompositionSurface **);
    HRESULT (STDMETHODCALLTYPE *CreateVirtualSurface)(IDCompositionDevice *, UINT, UINT, DXGI_FORMAT, DXGI_ALPHA_MODE, IDCompositionVirtualSurface **);
    HRESULT (STDMETHODCALLTYPE *CreateSurfaceFromHandle)(IDCompositionDevice *, HANDLE, IUnknown **);
    HRESULT (STDMETHODCALLTYPE *CreateSurfaceFromHwnd)(IDCompositionDevice *, HWND, IUnknown **);
    HRESULT (STDMETHODCALLTYPE *CreateTranslateTransform)(IDCompositionDevice *, IDCompositionTranslateTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateScaleTransform)(IDCompositionDevice *, IDCompositionScaleTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateRotateTransform)(IDCompositionDevice *, IDCompositionRotateTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateSkewTransform)(IDCompositionDevice *, IDCompositionSkewTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateMatrixTransform)(IDCompositionDevice *, IDCompositionMatrixTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateTransformGroup)(IDCompositionDevice *, IDCompositionTransform **, UINT, IDCompositionTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateTranslateTransform3D)(IDCompositionDevice *, IDCompositionTranslateTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateScaleTransform3D)(IDCompositionDevice *, IDCompositionScaleTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateRotateTransform3D)(IDCompositionDevice *, IDCompositionRotateTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateMatrixTransform3D)(IDCompositionDevice *, IDCompositionMatrixTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateTransform3DGroup)(IDCompositionDevice *, IDCompositionTransform3D **, UINT, IDCompositionTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateEffectGroup)(IDCompositionDevice *, IDCompositionEffectGroup **);
    HRESULT (STDMETHODCALLTYPE *CreateRectangleClip)(IDCompositionDevice *, IDCompositionRectangleClip **);
    HRESULT (STDMETHODCALLTYPE *CreateAnimation)(IDCompositionDevice *, IDCompositionAnimation **);
    HRESULT (STDMETHODCALLTYPE *CheckDeviceState)(IDCompositionDevice *, BOOL *);
} IDCompositionDeviceVtbl;

struct IDCompositionDevice
{
    const IDCompositionDeviceVtbl *lpVtbl;
};

typedef struct IDCompositionDevice3Vtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionDevice3 *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionDevice3 *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionDevice3 *);
    HRESULT (STDMETHODCALLTYPE *Commit)(IDCompositionDevice3 *);
    HRESULT (STDMETHODCALLTYPE *WaitForCommitCompletion)(IDCompositionDevice3 *);
    HRESULT (STDMETHODCALLTYPE *GetFrameStatistics)(IDCompositionDevice3 *, void *);
    HRESULT (STDMETHODCALLTYPE *CreateVisual)(IDCompositionDevice3 *, IDCompositionVisual **);
    HRESULT (STDMETHODCALLTYPE *CreateSurfaceFactory)(IDCompositionDevice3 *, IUnknown *, IUnknown **);
    HRESULT (STDMETHODCALLTYPE *CreateSurface)(IDCompositionDevice3 *, UINT, UINT, DXGI_FORMAT, DXGI_ALPHA_MODE, IDCompositionSurface **);
    HRESULT (STDMETHODCALLTYPE *CreateVirtualSurface)(IDCompositionDevice3 *, UINT, UINT, DXGI_FORMAT, DXGI_ALPHA_MODE, IDCompositionVirtualSurface **);
    HRESULT (STDMETHODCALLTYPE *CreateTranslateTransform)(IDCompositionDevice3 *, IDCompositionTranslateTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateScaleTransform)(IDCompositionDevice3 *, IDCompositionScaleTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateRotateTransform)(IDCompositionDevice3 *, IDCompositionRotateTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateSkewTransform)(IDCompositionDevice3 *, IDCompositionSkewTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateMatrixTransform)(IDCompositionDevice3 *, IDCompositionMatrixTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateTransformGroup)(IDCompositionDevice3 *, IDCompositionTransform **, UINT, IDCompositionTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateTranslateTransform3D)(IDCompositionDevice3 *, IDCompositionTranslateTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateScaleTransform3D)(IDCompositionDevice3 *, IDCompositionScaleTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateRotateTransform3D)(IDCompositionDevice3 *, IDCompositionRotateTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateMatrixTransform3D)(IDCompositionDevice3 *, IDCompositionMatrixTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateTransform3DGroup)(IDCompositionDevice3 *, IDCompositionTransform3D **, UINT, IDCompositionTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateEffectGroup)(IDCompositionDevice3 *, IDCompositionEffectGroup **);
    HRESULT (STDMETHODCALLTYPE *CreateRectangleClip)(IDCompositionDevice3 *, IDCompositionRectangleClip **);
    HRESULT (STDMETHODCALLTYPE *CreateAnimation)(IDCompositionDevice3 *, IDCompositionAnimation **);
    /* IDCompositionDevice3 */
    HRESULT (STDMETHODCALLTYPE *CreateGaussianBlurEffect)(IDCompositionDevice3 *, void **);
    HRESULT (STDMETHODCALLTYPE *CreateBrightnessEffect)(IDCompositionDevice3 *, void **);
    HRESULT (STDMETHODCALLTYPE *CreateColorMatrixEffect)(IDCompositionDevice3 *, void **);
    HRESULT (STDMETHODCALLTYPE *CreateShadowEffect)(IDCompositionDevice3 *, void **);
    HRESULT (STDMETHODCALLTYPE *CreateHueRotationEffect)(IDCompositionDevice3 *, void **);
    HRESULT (STDMETHODCALLTYPE *CreateSaturationEffect)(IDCompositionDevice3 *, void **);
    HRESULT (STDMETHODCALLTYPE *CreateTurbulenceEffect)(IDCompositionDevice3 *, void **);
    HRESULT (STDMETHODCALLTYPE *CreateLinearTransferEffect)(IDCompositionDevice3 *, void **);
    HRESULT (STDMETHODCALLTYPE *CreateTableTransferEffect)(IDCompositionDevice3 *, void **);
    HRESULT (STDMETHODCALLTYPE *CreateCompositeEffect)(IDCompositionDevice3 *, void **);
    HRESULT (STDMETHODCALLTYPE *CreateBlendEffect)(IDCompositionDevice3 *, void **);
    HRESULT (STDMETHODCALLTYPE *CreateArithmeticCompositeEffect)(IDCompositionDevice3 *, void **);
    HRESULT (STDMETHODCALLTYPE *CreateAffineTransform2DEffect)(IDCompositionDevice3 *, void **);
} IDCompositionDevice3Vtbl;

struct IDCompositionDevice3
{
    const IDCompositionDevice3Vtbl *lpVtbl;
};

typedef struct IDCompositionDesktopDeviceVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IDCompositionDesktopDevice *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IDCompositionDesktopDevice *);
    ULONG (STDMETHODCALLTYPE *Release)(IDCompositionDesktopDevice *);
    HRESULT (STDMETHODCALLTYPE *Commit)(IDCompositionDesktopDevice *);
    HRESULT (STDMETHODCALLTYPE *WaitForCommitCompletion)(IDCompositionDesktopDevice *);
    HRESULT (STDMETHODCALLTYPE *GetFrameStatistics)(IDCompositionDesktopDevice *, void *);
    HRESULT (STDMETHODCALLTYPE *CreateVisual)(IDCompositionDesktopDevice *, IDCompositionVisual **);
    HRESULT (STDMETHODCALLTYPE *CreateSurfaceFactory)(IDCompositionDesktopDevice *, IUnknown *, IUnknown **);
    HRESULT (STDMETHODCALLTYPE *CreateSurface)(IDCompositionDesktopDevice *, UINT, UINT, DXGI_FORMAT, DXGI_ALPHA_MODE, IDCompositionSurface **);
    HRESULT (STDMETHODCALLTYPE *CreateVirtualSurface)(IDCompositionDesktopDevice *, UINT, UINT, DXGI_FORMAT, DXGI_ALPHA_MODE, IDCompositionVirtualSurface **);
    HRESULT (STDMETHODCALLTYPE *CreateTranslateTransform)(IDCompositionDesktopDevice *, IDCompositionTranslateTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateScaleTransform)(IDCompositionDesktopDevice *, IDCompositionScaleTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateRotateTransform)(IDCompositionDesktopDevice *, IDCompositionRotateTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateSkewTransform)(IDCompositionDesktopDevice *, IDCompositionSkewTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateMatrixTransform)(IDCompositionDesktopDevice *, IDCompositionMatrixTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateTransformGroup)(IDCompositionDesktopDevice *, IDCompositionTransform **, UINT, IDCompositionTransform **);
    HRESULT (STDMETHODCALLTYPE *CreateTranslateTransform3D)(IDCompositionDesktopDevice *, IDCompositionTranslateTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateScaleTransform3D)(IDCompositionDesktopDevice *, IDCompositionScaleTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateRotateTransform3D)(IDCompositionDesktopDevice *, IDCompositionRotateTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateMatrixTransform3D)(IDCompositionDesktopDevice *, IDCompositionMatrixTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateTransform3DGroup)(IDCompositionDesktopDevice *, IDCompositionTransform3D **, UINT, IDCompositionTransform3D **);
    HRESULT (STDMETHODCALLTYPE *CreateEffectGroup)(IDCompositionDesktopDevice *, IDCompositionEffectGroup **);
    HRESULT (STDMETHODCALLTYPE *CreateRectangleClip)(IDCompositionDesktopDevice *, IDCompositionRectangleClip **);
    HRESULT (STDMETHODCALLTYPE *CreateAnimation)(IDCompositionDesktopDevice *, IDCompositionAnimation **);
    /* IDCompositionDesktopDevice */
    HRESULT (STDMETHODCALLTYPE *CreateTargetForHwnd)(IDCompositionDesktopDevice *, HWND, BOOL, IDCompositionTarget **);
    HRESULT (STDMETHODCALLTYPE *CreateSurfaceFromHandle)(IDCompositionDesktopDevice *, HANDLE, IUnknown **);
    HRESULT (STDMETHODCALLTYPE *CreateSurfaceFromHwnd)(IDCompositionDesktopDevice *, HWND, IUnknown **);
} IDCompositionDesktopDeviceVtbl;

struct IDCompositionDesktopDevice
{
    const IDCompositionDesktopDeviceVtbl *lpVtbl;
};
