/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Internal D3D11 primitives shared between gpud3d, backdrop, and chrome
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#pragma once

#include <windows.h>
#include <d3d11.h>
#include <libernt/dwmframe.h>

struct DwmGpuTexture
{
    ID3D11Texture2D *Resource;
    ID3D11ShaderResourceView *View;
    ID3D11RenderTargetView *Target;
    LONG Width, Height;
    DXGI_FORMAT Format;

    void Reset()
    {
        if (Target != NULL) { Target->Release(); Target = NULL; }
        if (View != NULL) { View->Release(); View = NULL; }
        if (Resource != NULL) { Resource->Release(); Resource = NULL; }
        Width = Height = 0;
        Format = DXGI_FORMAT_UNKNOWN;
    }
};

struct DwmGpuConstants
{
    FLOAT Rectangle[4], TargetSize[4], SourceSize[4], ClientRect[4], CaptureRect[4];
    FLOAT Brush[4], Colorization[4], ColorKey[4], Flags[4], Extra[4], Shadow[4], Filter[4];
    FLOAT SampleExtent[4], SampleOrigin[4];
    FLOAT FrameKey[4], FrameClient[4], FrameButtons[4], SourceOrigin[4];
    FLOAT Taps[33][4];
    FLOAT SourceScale[4];
    FLOAT WorldMatrix[16];
    FLOAT ClipMatrix[16];
    FLOAT ClipRect[4];
    FLOAT ClipRadiiX[4];
    FLOAT ClipRadiiY[4];
    FLOAT ClipMatrix2[16];
    FLOAT ClipRect2[4];
    FLOAT ClipRadiiX2[4];
    FLOAT ClipRadiiY2[4];
    FLOAT Presentation[4]; /* quarter turns, unscaled, client size in source sizes */
    FLOAT ColorSpace[4];   /* black level, 1 / range or 0, transfer function, BT.2020 */
};

enum DwmGpuShader
{
    DwmShaderSolid = 0,
    DwmShaderCopy,
    DwmShaderWindow,
    DwmShaderFilter,
    DwmShaderShadow,
    DwmShaderBlurCopy,
    DwmShaderPointerSprite,
    DwmShaderVisual,
    DwmShaderBackdrop,
    DwmShaderChrome,
    DwmShaderBorder,
    DwmShaderCopyPlain,
    DwmShaderWindowPlain,
    DwmShaderWindowOpaque,
    DwmShaderKawase,
    DwmShaderProgressive,
    DwmShaderFilterInner,
    DwmShaderPictureLayer,
    DwmShaderBackdropPlain,
    DwmShaderCount
};

struct DwmGpuBlurResult
{
    const DwmGpuTexture *Texture;
    RECT Bounds;
    LONG Width;
    LONG Height;
};

BOOL DwmGpuInternalIsActive(void);
BOOL DwmGpuInternalCapturingSnapshot(void);
BOOL DwmGpuInternalReadScene(RECT *Scene);
BOOL DwmGpuInternalShownBackdrop(ULONG SurfaceId, DwmGpuBlurResult *Out);
LONG DwmGpuInternalCanvasWidth(void);
LONG DwmGpuInternalCanvasHeight(void);
DwmGpuTexture *DwmGpuInternalCanvas(void);
const DwmGpuTexture *DwmGpuInternalWallpaper(void);

BOOL DwmGpuInternalCreateTexture(DwmGpuTexture &Image, LONG Width, LONG Height,
                                 BOOL RenderTarget, const BYTE *Pixels = NULL,
                                 ULONG Pitch = 0,
                                 DXGI_FORMAT Format = DXGI_FORMAT_B8G8R8A8_UNORM);
BOOL DwmGpuInternalEnsureTexture(DwmGpuTexture &Image, LONG Width, LONG Height,
                                 BOOL RenderTarget,
                                 DXGI_FORMAT Format = DXGI_FORMAT_B8G8R8A8_UNORM);
void DwmGpuInternalBuildWeights(ULONG Radius, DwmGpuConstants &Data);
void DwmGpuInternalSetSampleRegion(DwmGpuConstants &Data, const DwmGpuTexture &Image,
                                   const RECT &Region);
void DwmGpuInternalSetSampleExtent(DwmGpuConstants &Data, const DwmGpuTexture &Image,
                                   LONG Width, LONG Height);
RECT DwmGpuInternalClipDraw(const RECT &Bounds);
BOOL DwmGpuInternalDrawIntersects(const RECT &Bounds);
BOOL DwmGpuInternalDraw(DwmGpuTexture &Target, DwmGpuShader Program, const RECT &Clip,
                        DwmGpuConstants &Data,
                        ID3D11ShaderResourceView *Source = NULL,
                        ID3D11ShaderResourceView *Backdrop = NULL,
                        BOOL Blend = FALSE, BOOL Premultiplied = FALSE,
                        ID3D11ShaderResourceView *Aux = NULL,
                        ID3D11BlendState *BlendOverride = NULL);
BOOL DwmGpuInternalFilterCapture(const RECT &Bounds, ULONG Radius, const RECT *Shown, ULONG ShownCount,
                                 DwmGpuBlurResult *Out);
const DwmGpuBlurResult *DwmBackdropPanelCapture(const DWM_WIN *Window);
BOOL DwmBackdropKeyMaterial(const DWM_WIN *Window, LONG OriginX, LONG OriginY, DwmGpuConstants &Data,
                            DwmGpuBlurResult *Blur);
BOOL DwmBackdropRenderSolidBands(DwmGpuTexture &Canvas,
                                 LONGLONG Left, LONGLONG Top,
                                 LONG Width, LONG Height,
                                 const RECT *Bands, ULONG BandCount,
                                 COLORREF Color, FLOAT WinAlpha,
                                 FLOAT CornerRadius);
