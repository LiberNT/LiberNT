/* SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF <arif193@gmail.com>
 */

/* GPU backdrop dependencies. These compare metadata, never window pixels. */
#pragma once

#include <assert.h>

typedef struct _DWM_GPU_SCENE_SPACE
{
    LONG OriginX, OriginY, Width, Height;
    ULONG BlurRadius;
    RECT ShadowMargins;
} DWM_GPU_SCENE_SPACE;

#define DWM_GPU_LOWER_UNKNOWN 0xffffffffu

typedef struct _DWM_GPU_SCENE_CACHE
{
    DWM_WIN Windows[DWM_MAX_WINDOWS];
    RECTL BlurRects[DWM_MAX_BLUR_RECTS];
    ULONG Count, BlurRectCount;
    DWM_GPU_SCENE_SPACE Space;
    RECT AnimationDamage;
    BOOL Valid;
} DWM_GPU_SCENE_CACHE;

static inline BOOL
DwmGpuSceneHasSurface(const DWM_WIN *Windows, ULONG Count,
                      ULONG SurfaceId, BOOL Client)
{
    ULONG Index;

    /* The wallpaper is synthesized by Begin, outside the window snapshot. */
    if (SurfaceId == (ULONG)-1 && !Client)
        return TRUE;
    for (Index = 0; Index < Count; ++Index)
    {
        if (Windows[Index].SurfaceId == SurfaceId &&
            (!Client || Windows[Index].DxGlobalShare != 0))
            return TRUE;
    }
    return FALSE;
}

static DWM_WIN
DwmGpuCacheBlurOwner(const DWM_WIN *Window)
{
    DWM_WIN Key = *Window;

    /* Own pixels and a packed region-array offset do not change the lower
     * scene. The filter key separately checks the actual capture rectangle.
     * A retained client publishes each frame in another buffer, so only
     * whether it has a client layer is kept of that buffer's identity. */
    Key.Damaged = 0;
    Key.BaseUpdateId = 0;
    Key.BasePreviousUpdateId = 0;
    memset(&Key.BaseDirtyRect, 0, sizeof(Key.BaseDirtyRect));
    Key.DxGlobalShare = Key.DxGlobalShare != 0;
    Key.DxGeneration = 0;
    Key.DxUpdateId = 0;
    Key.DxPreviousUpdateId = 0;
    memset(&Key.DxDirty, 0, sizeof(Key.DxDirty));
    Key.BlurRectBase = 0;
    return Key;
}

static BOOL
DwmGpuSceneRegionsSame(const DWM_WIN *A, const DWM_WIN *B,
                       const RECTL *ARects, ULONG ACount,
                       const RECTL *BRects, ULONG BCount)
{
    if (A->BlurRectBase > ACount || A->BlurRectCount > ACount - A->BlurRectBase ||
        B->BlurRectBase > BCount || B->BlurRectCount > BCount - B->BlurRectBase)
        return FALSE;
    return A->BlurRectCount == B->BlurRectCount &&
           (A->BlurRectCount == 0 ||
            memcmp(ARects + A->BlurRectBase, BRects + B->BlurRectBase,
                   A->BlurRectCount * sizeof(*ARects)) == 0);
}

static BOOL
DwmGpuSceneWindowSame(const DWM_WIN *A, const DWM_WIN *B,
                      const RECTL *ARects, ULONG ACount,
                      const RECTL *BRects, ULONG BCount)
{
    DWM_WIN Left = *A, Right = *B;

    Left.Damaged = Right.Damaged = 0;
    Left.BlurRectBase = Right.BlurRectBase = 0;
    Left.DxPreviousUpdateId = Right.DxPreviousUpdateId = 0;
    memset(&Left.DxDirty, 0, sizeof(Left.DxDirty));
    memset(&Right.DxDirty, 0, sizeof(Right.DxDirty));
    return memcmp(&Left, &Right, sizeof(Left)) == 0 &&
           DwmGpuSceneRegionsSame(A, B, ARects, ACount, BRects, BCount);
}

static inline BOOL
DwmGpuSceneClientChanged(const DWM_WIN *Current, ULONGLONG OldUpdateId, const DWM_GPU_WINDOW_GEOMETRY *Client,
                         const DWM_GPU_SCENE_SPACE *Space, const RECT *Interest)
{
    const BOOL Exact = Current->DxPreviousUpdateId != 0 && Current->DxPreviousUpdateId <= OldUpdateId;
    const ULONG Count = Exact ? Current->DxDirty.Count : 1;
    ULONG Index;

    assert(OldUpdateId != 0);
    assert(Count <= DWM_MAX_DX_DIRTY_RECTS);
    for (Index = 0; Index < Count; ++Index)
    {
        const RECTL Whole = {0, 0, Client->Width, Client->Height};
        const RECTL *Part = Exact ? &Current->DxDirty.Rects[Index] : &Whole;
        RECT Changed;

        if (DwmGpuDamageBounds(&Changed, Space->Width, Space->Height,
                               Client->Left + Part->left - 1, Client->Top + Part->top - 1,
                               Client->Left + Part->right + 1, Client->Top + Part->bottom + 1) &&
            DwmGpuDamageIntersects(&Changed, Interest))
            return TRUE;
    }
    return FALSE;
}

static BOOL
DwmGpuSceneWindowSameForCapture(const DWM_WIN *Current, const DWM_WIN *Old,
                                const RECTL *CurrentRects, ULONG CurrentRectCount,
                                const RECTL *OldRects, ULONG OldRectCount,
                                const DWM_GPU_SCENE_SPACE *Space,
                                const RECT *CurrentInterest, const RECT *OldInterest)
{
    DWM_WIN CurrentKey, OldKey;
    RECT Changed;
    const RECTL *Dirty = &Current->BaseDirtyRect;

    if (DwmGpuSceneWindowSame(Current, Old, CurrentRects, CurrentRectCount,
                              OldRects, OldRectCount))
        return TRUE;

    if (Current->AnimFlags != 0 || Old->AnimFlags != 0)
        return FALSE;

    CurrentKey = *Current;
    OldKey = *Old;
    if (Current->DxUpdateId != Old->DxUpdateId)
    {
        DWM_GPU_WINDOW_GEOMETRY Owner, Client;

        /* A client publication changes client pixels, not the surrounding
         * shadow. A capture can intersect that shadow while lying entirely
         * outside the client. Include a sampling guard and keep comparing
         * every other field below, so geometry, resource and visual changes
         * still invalidate the cached backdrop. */
        if (Current->DxGlobalShare == 0 || Old->DxGlobalShare == 0 ||
            Old->DxUpdateId == 0 || Current->DxUpdateId <= Old->DxUpdateId ||
            !DwmGpuWindowGeometry(Current, Space->OriginX, Space->OriginY, &Owner) ||
            !DwmGpuClientGeometry(Current, &Owner, &Client))
            return FALSE;

        if (DwmGpuSceneClientChanged(Current, Old->DxUpdateId, &Client, Space, CurrentInterest) ||
            DwmGpuSceneClientChanged(Current, Old->DxUpdateId, &Client, Space, OldInterest))
            return FALSE;

        /* A retained client presents each frame from another buffer. */
        CurrentKey.DxGlobalShare = OldKey.DxGlobalShare;
        CurrentKey.DxGeneration = OldKey.DxGeneration;
        CurrentKey.DxUpdateId = OldKey.DxUpdateId;
        if (DwmGpuSceneWindowSame(&CurrentKey, &OldKey, CurrentRects, CurrentRectCount,
                                  OldRects, OldRectCount))
            return TRUE;
    }

    /* One completed GDI FRONT publication supplies its exact dirty bounds.
     * A lower window can change elsewhere without changing this capture.
     * The previous ID must match the snapshot: otherwise an intervening
     * publication could have touched the capture outside the latest rect. */
    if (Old->BaseUpdateId == 0 ||
        Current->BaseUpdateId <= Old->BaseUpdateId ||
        Current->BasePreviousUpdateId != Old->BaseUpdateId ||
        Dirty->left < 0 || Dirty->top < 0 ||
        Dirty->right > Current->cx || Dirty->bottom > Current->cy ||
        Dirty->left >= Dirty->right || Dirty->top >= Dirty->bottom)
        return FALSE;

    RECTL Expanded = *Dirty;
    if (Current->BaseClientWidth != 0 && Current->BaseClientHeight != 0 &&
        Current->ClientWidth > 0 && Current->ClientHeight > 0)
    {
        LONG ClientR = Current->ClientX + Current->ClientWidth;
        LONG ClientB = Current->ClientY + Current->ClientHeight;
        LONG SrcR = Current->ClientX + (LONG)Current->BaseClientWidth;
        LONG SrcB = Current->ClientY + (LONG)Current->BaseClientHeight;
        LONG OvL = max(Expanded.left, Current->ClientX);
        LONG OvT = max(Expanded.top, Current->ClientY);
        LONG OvR = min(Expanded.right, SrcR);
        LONG OvB = min(Expanded.bottom, SrcB);
        if (OvL < OvR && OvT < OvB)
        {
            LONG ScL = Current->ClientX + (LONG)(((LONGLONG)(OvL - Current->ClientX) * Current->ClientWidth) / (LONG)Current->BaseClientWidth) - 1;
            LONG ScT = Current->ClientY + (LONG)(((LONGLONG)(OvT - Current->ClientY) * Current->ClientHeight) / (LONG)Current->BaseClientHeight) - 1;
            LONG ScR = Current->ClientX + (LONG)(((LONGLONG)(OvR - Current->ClientX) * Current->ClientWidth + (LONG)Current->BaseClientWidth - 1) / (LONG)Current->BaseClientWidth) + 1;
            LONG ScB = Current->ClientY + (LONG)(((LONGLONG)(OvB - Current->ClientY) * Current->ClientHeight + (LONG)Current->BaseClientHeight - 1) / (LONG)Current->BaseClientHeight) + 1;
            Expanded.left = min(Expanded.left, max(ScL, Current->ClientX));
            Expanded.top = min(Expanded.top, max(ScT, Current->ClientY));
            Expanded.right = max(Expanded.right, min(ScR, ClientR));
            Expanded.bottom = max(Expanded.bottom, min(ScB, ClientB));
        }
    }

    if (DwmGpuDamageBounds(&Changed, Space->Width, Space->Height,
                           (LONGLONG)Current->x - Space->OriginX + Expanded.left - 1,
                           (LONGLONG)Current->y - Space->OriginY + Expanded.top - 1,
                           (LONGLONG)Current->x - Space->OriginX + Expanded.right + 1,
                           (LONGLONG)Current->y - Space->OriginY + Expanded.bottom + 1) &&
        (DwmGpuDamageIntersects(&Changed, CurrentInterest) ||
         DwmGpuDamageIntersects(&Changed, OldInterest)))
        return FALSE;

    CurrentKey.BaseUpdateId = OldKey.BaseUpdateId;
    CurrentKey.BasePreviousUpdateId = OldKey.BasePreviousUpdateId;
    CurrentKey.BaseDirtyRect = OldKey.BaseDirtyRect;
    return DwmGpuSceneWindowSame(&CurrentKey, &OldKey,
                                  CurrentRects, CurrentRectCount,
                                  OldRects, OldRectCount);
}

static BOOL
DwmGpuSceneWindowBounds(const DWM_WIN *Window, const DWM_GPU_SCENE_SPACE *Space,
                        BOOL Capture, RECT *Bounds)
{
    ULONG Radius = 0;
    BOOL NeedsCapture = DwmBackdropPlanNeedsLowerSceneCapture(Window, Space->BlurRadius, &Radius);
    DWM_GPU_WINDOW_GEOMETRY Geometry, Client;
    LONGLONG Left, Top, Right, Bottom;

    if (!DwmGpuWindowGeometry(Window, Space->OriginX, Space->OriginY, &Geometry) ||
        ((Window->LayerFlags & DWM_LWA_ALPHA) && Window->Alpha == 0) ||
        (Capture && !NeedsCapture))
        return FALSE;
    Left = Geometry.Left; Top = Geometry.Top;
    Right = Left + Geometry.Width; Bottom = Top + Geometry.Height;
    if (Capture)
    {
        Left -= Radius; Top -= Radius;
        Right += Radius; Bottom += Radius;
    }
    else if (Window->LayerFlags & DWM_WINDOW_NC_SHADOW)
    {
        Left -= Space->ShadowMargins.left; Top -= Space->ShadowMargins.top;
        Right += Space->ShadowMargins.right; Bottom += Space->ShadowMargins.bottom;
    }
    /* Client DX surfaces can extend beyond the base window bounds. A whole
     * glass material also captures their lower scene independently. */
    if (Window->DxGlobalShare != 0 && Window->DxUpdateId != 0 &&
        DwmGpuClientGeometry(Window, &Geometry, &Client) &&
        (!Capture || (NeedsCapture && Window->BackdropType == DWM_BACKDROP_TRANSIENT &&
                      Window->BackdropRegion == DWM_BACKDROP_REGION_WINDOW)))
    {
        ULONG Margin = Capture ? Radius : 0;

        Left = min(Left, Client.Left - Margin); Top = min(Top, Client.Top - Margin);
        Right = max(Right, Client.Left + Client.Width + Margin);
        Bottom = max(Bottom, Client.Top + Client.Height + Margin);
    }
    return DwmGpuDamageBounds(Bounds, Space->Width, Space->Height, Left, Top, Right, Bottom);
}

static inline LONGLONG
DwmGpuOccluderHiddenArea(const DWM_WIN *Windows, ULONG Index,
                         const DWM_GPU_SCENE_SPACE *Space, const RECT *Visible)
{
    LONGLONG Hidden = 0;
    ULONG Lower;

    for (Lower = 0; Lower < Index; ++Lower)
    {
        RECT Bounds, Overlap;

        if (DwmGpuSceneWindowBounds(&Windows[Lower], Space, FALSE, &Bounds) &&
            IntersectRect(&Overlap, &Bounds, Visible))
            Hidden += (LONGLONG)(Overlap.right - Overlap.left) * (Overlap.bottom - Overlap.top);
    }
    return Hidden;
}

static inline void
DwmGpuSceneOcclusion(const DWM_WIN *Windows, ULONG Count,
                      const DWM_GPU_SCENE_SPACE *Space, RECT *Occlusion)
{
    RECT Cover = {0};

    /* One opaque rectangle per layer bounds the amount of clipping work.
     * A backdrop capture between that layer and its cover needs the lower
     * pixels even where the cover will eventually hide them. */
    while (Count != 0)
    {
        const DWM_WIN *Window = &Windows[--Count];
        DWM_GPU_WINDOW_GEOMETRY Geometry;
        RECT Capture, Bounds;
        BOOL Captures = DwmGpuSceneWindowBounds(Window, Space, TRUE, &Capture);
        LONG Inset;

        Occlusion[Count + 1] = Cover;
        if (Captures && DwmGpuDamageIntersects(&Cover, &Capture))
            SetRectEmpty(&Cover);
        if (Captures || Window->Generation == 0 || Window->BaseUpdateId == 0 ||
            Window->AnimFlags != 0 ||
            (Window->LayerFlags & (DWM_LWA_COLORKEY | DWM_WINDOW_SHAPED)) ||
            (Window->LayerFlags & (DWM_WINDOW_PREMULTIPLIED_ALPHA | DWM_WINDOW_FRAME_ALPHA)) ||
            (Window->BlurFlags & DWM_BLUR_ENABLE) ||
            (Window->ChromeFlags & (DWM_CHROME_NO_REDIRECTION | DWM_CHROME_DWM_CAPTION)) != 0 ||
            ((Window->LayerFlags & DWM_LWA_ALPHA) && Window->Alpha < 255) ||
            !DwmGpuWindowGeometry(Window, Space->OriginX, Space->OriginY, &Geometry))
            continue;

        /* Keep rounded edges and their antialiasing outside the cover. */
        Inset = Window->CornerRadius != 0 ?
            min(Window->CornerRadius, (ULONG)min(Geometry.Width / 2, Geometry.Height / 2)) + 1 : 0;
        if (!DwmGpuDamageBounds(&Bounds, Space->Width, Space->Height,
                Geometry.Left + Inset, Geometry.Top + Inset,
                Geometry.Left + Geometry.Width - Inset,
                Geometry.Top + Geometry.Height - Inset))
            continue;
        if ((ULONGLONG)(Bounds.right - Bounds.left) * (Bounds.bottom - Bounds.top) >
            (ULONGLONG)(Cover.right - Cover.left) * (Cover.bottom - Cover.top))
            Cover = Bounds;
    }
    Occlusion[0] = Cover; /* Wallpaper precedes every window. */
}

static void
DwmGpuSceneIncludeWindow(RECT *Damage, const DWM_WIN *Window,
                         const DWM_GPU_SCENE_SPACE *Space)
{
    RECT Bounds;

    if (DwmGpuSceneWindowBounds(Window, Space, FALSE, &Bounds))
        DwmGpuDamageUnion(Damage, &Bounds);
}

static RECT
DwmGpuSceneAnimationDamage(const DWM_GPU_SCENE_CACHE *Cache,
                           const DWM_WIN *Windows, ULONG Count,
                           const DWM_GPU_SCENE_SPACE *Space)
{
    RECT Damage = {0};
    ULONG Index, Other;

    /* Retain the last presented footprint as well as the new destination.
     * Include client surfaces and shadows outside the kernel's base-window
     * damage, including animation start, cancellation and disappearance.
     * A replaced surface needs both footprints too: matching its slot here
     * only unions damage, and never permits resource or blur-cache reuse. */
    for (Index = 0; Index < Count; ++Index)
    {
        if (Windows[Index].AnimFlags == 0)
            continue;
        DwmGpuSceneIncludeWindow(&Damage, &Windows[Index], Space);
        for (Other = 0; Cache->Valid && Other < Cache->Count; ++Other)
        {
            if (Windows[Index].SurfaceId == Cache->Windows[Other].SurfaceId)
            {
                DwmGpuSceneIncludeWindow(&Damage, &Cache->Windows[Other], &Cache->Space);
                break;
            }
        }
    }
    for (Index = 0; Cache->Valid && Index < Cache->Count; ++Index)
    {
        if (Cache->Windows[Index].AnimFlags == 0)
            continue;
        DwmGpuSceneIncludeWindow(&Damage, &Cache->Windows[Index], &Cache->Space);
        for (Other = 0; Other < Count; ++Other)
        {
            if (Cache->Windows[Index].SurfaceId == Windows[Other].SurfaceId)
            {
                DwmGpuSceneIncludeWindow(&Damage, &Windows[Other], Space);
                break;
            }
        }
    }
    return Damage;
}

static BOOL
DwmGpuSceneDependencies(const DWM_WIN *Windows, ULONG Count,
                        const DWM_GPU_SCENE_SPACE *Space, RECT Interest,
                        BOOL *Relevant, RECT *Required)
{
    /* Walk downward: another glass layer can bring more lower pixels into
     * the capture, but windows above that layer cannot affect its backdrop. */
    while (Count != 0)
    {
        const DWM_WIN *Window = &Windows[--Count];
        RECT Bounds, Capture;

        /* A lower window must preserve every pixel sampled by intervening
         * glass layers, including samples outside the owner's own capture. */
        Required[Count] = Interest;
        Relevant[Count] = DwmGpuSceneWindowBounds(Window, Space, FALSE, &Bounds) &&
                          DwmGpuDamageIntersects(&Bounds, &Interest);
        if (Relevant[Count] && DwmGpuSceneWindowBounds(Window, Space, TRUE, &Capture))
        {
            Interest.left = min(Interest.left, Capture.left);
            Interest.top = min(Interest.top, Capture.top);
            Interest.right = max(Interest.right, Capture.right);
            Interest.bottom = max(Interest.bottom, Capture.bottom);
        }
    }
    return TRUE;
}

static BOOL
DwmGpuSceneBelowSame(const DWM_GPU_SCENE_CACHE *Cache,
                     const DWM_WIN *Windows, ULONG OwnerIndex, ULONG OldOwner, RECT Capture,
                     const RECTL *BlurRects, ULONG BlurRectCount)
{
    BOOL CurrentRelevant[DWM_MAX_WINDOWS], PreviousRelevant[DWM_MAX_WINDOWS];
    RECT CurrentRequired[DWM_MAX_WINDOWS], PreviousRequired[DWM_MAX_WINDOWS];
    ULONG CurrentIndex = 0, PreviousIndex = 0;

    if (!DwmGpuSceneDependencies(Windows, OwnerIndex, &Cache->Space, Capture,
                                 CurrentRelevant, CurrentRequired) ||
        !DwmGpuSceneDependencies(Cache->Windows, OldOwner, &Cache->Space, Capture,
                                 PreviousRelevant, PreviousRequired))
        return FALSE;
    for (;;)
    {
        while (CurrentIndex < OwnerIndex && !CurrentRelevant[CurrentIndex]) ++CurrentIndex;
        while (PreviousIndex < OldOwner && !PreviousRelevant[PreviousIndex]) ++PreviousIndex;
        if (CurrentIndex == OwnerIndex || PreviousIndex == OldOwner)
            return CurrentIndex == OwnerIndex && PreviousIndex == OldOwner;
        if (!DwmGpuSceneWindowSameForCapture(&Windows[CurrentIndex],
                                              &Cache->Windows[PreviousIndex],
                                              BlurRects, BlurRectCount,
                                              Cache->BlurRects, Cache->BlurRectCount,
                                              &Cache->Space,
                                              &CurrentRequired[CurrentIndex],
                                              &PreviousRequired[PreviousIndex]))
            return FALSE;
        ++CurrentIndex;
        ++PreviousIndex;
    }
}

/* The parts of DwmGpuFrameBlurInterests under which the scene changed, or DWM_GPU_LOWER_UNKNOWN */
static ULONG
DwmGpuSceneLowerChanges(const DWM_GPU_SCENE_CACHE *Cache,
                        const DWM_WIN *Windows, ULONG OwnerIndex,
                        const RECTL *BlurRects, ULONG BlurRectCount)
{
    DWM_WIN Owner = DwmGpuCacheBlurOwner(&Windows[OwnerIndex]), Previous;
    ULONG OldOwner, Count, Index, Changes = 0;
    RECT Interests[4];

    if (Owner.AnimFlags != 0 || !DwmGpuSceneWindowBounds(&Owner, &Cache->Space, TRUE, &Interests[0]))
        return DWM_GPU_LOWER_UNKNOWN;
    for (OldOwner = 0; OldOwner < Cache->Count; ++OldOwner)
        if (Cache->Windows[OldOwner].SurfaceId == Owner.SurfaceId &&
            Cache->Windows[OldOwner].Generation == Owner.Generation)
            break;
    if (OldOwner == Cache->Count)
        return DWM_GPU_LOWER_UNKNOWN;
    Previous = DwmGpuCacheBlurOwner(&Cache->Windows[OldOwner]);
    if (memcmp(&Owner, &Previous, sizeof(Owner)) != 0 ||
        !DwmGpuSceneRegionsSame(&Windows[OwnerIndex], &Cache->Windows[OldOwner],
                                 BlurRects, BlurRectCount, Cache->BlurRects, Cache->BlurRectCount))
        return DWM_GPU_LOWER_UNKNOWN;
    Count = DwmGpuFrameBlurInterests(&Owner, Cache->Space.BlurRadius, Cache->Space.OriginX, Cache->Space.OriginY,
                                     Cache->Space.Width, Cache->Space.Height, Interests);
    for (Index = 0; Index < max(Count, 1u); ++Index)
    {
        if (!DwmGpuSceneBelowSame(Cache, Windows, OwnerIndex, OldOwner, Interests[Index], BlurRects, BlurRectCount))
            Changes |= 1u << Index;
    }
    return Count == 0 && Changes != 0 ? DWM_GPU_LOWER_UNKNOWN : Changes;
}

static void
DwmGpuCacheScene(DWM_GPU_SCENE_CACHE *Cache, const DWM_WIN *Windows,
                 ULONG Count, const RECTL *BlurRects, ULONG BlurRectCount,
                 const DWM_GPU_SCENE_SPACE *Space, BOOL RefreshBackdrop,
                 ULONG *LowerChanges)
{
    ULONG Index;
    BOOL Valid = Cache->Valid && !RefreshBackdrop &&
                 memcmp(&Cache->Space, Space, sizeof(*Space)) == 0;
    BOOL Same = Valid;
    RECT AnimationDamage = DwmGpuSceneAnimationDamage(Cache, Windows, Count, Space);

    for (Index = 0; Index < Count; ++Index)
    {
        DWM_WIN Current = Windows[Index];

        /* Damage is an edge notification; the publication IDs identify the
         * pixels. Keep every visual property and both publication IDs in the
         * lower-scene comparison, including order and surface generation. */
        Current.Damaged = 0;
        /* The same owner must terminate the unchanged prefix. Its regions
         * also determine whether an explicit blur precedes its own shadow
         * and material, so they must preserve the first capture's meaning. */
        LowerChanges[Index] = DWM_GPU_LOWER_UNKNOWN;
        if (Same && Index < Cache->Count &&
            Cache->Windows[Index].SurfaceId == Current.SurfaceId &&
            Cache->Windows[Index].Generation == Current.Generation &&
            DwmGpuSceneRegionsSame(&Cache->Windows[Index], &Current,
                                   Cache->BlurRects, Cache->BlurRectCount, BlurRects, BlurRectCount))
            LowerChanges[Index] = 0;
        else if (Valid)
            LowerChanges[Index] = DwmGpuSceneLowerChanges(Cache, Windows, Index, BlurRects, BlurRectCount);
        Same = Same && Index < Cache->Count && Current.AnimFlags == 0 &&
                DwmGpuSceneWindowSame(&Cache->Windows[Index], &Current,
                                      Cache->BlurRects, Cache->BlurRectCount, BlurRects, BlurRectCount);
    }
    /* Preserve the complete old stack until every dependency comparison is done. */
    for (Index = 0; Index < Count; ++Index)
    {
        Cache->Windows[Index] = Windows[Index];
        Cache->Windows[Index].Damaged = 0;
    }
    if (BlurRectCount != 0)
        memcpy(Cache->BlurRects, BlurRects, BlurRectCount * sizeof(*BlurRects));
    Cache->Count = Count;
    Cache->BlurRectCount = BlurRectCount;
    Cache->Space = *Space;
    Cache->AnimationDamage = AnimationDamage;
    /* The caller commits this snapshot only after a successful GPU present. */
    Cache->Valid = FALSE;
}
