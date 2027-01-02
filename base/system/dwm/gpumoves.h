/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Finds the largest area a frame shows at another place than the frame before
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

#define DWM_MOVE_PARTS    32
#define DWM_MOVE_MIN_AREA 4096

/* A window as the last presented frame showed it; Reach is all it covers, Inner what moves with it unchanged */
typedef struct _DWM_PLACE
{
    ULONG SurfaceId, Generation;
    LONG X, Y, Cx, Cy;
    ULONG BaseGeneration, DxGeneration;
    ULONGLONG BaseUpdateId, DxUpdateId;
    RECT Reach, Inner;
    BOOL Movable;
} DWM_PLACE;

typedef struct _DWM_PLACES
{
    DWM_PLACE Windows[DWM_MAX_WINDOWS];
    ULONG Count;
    LONG OriginX, OriginY, Width, Height;
    BOOL Valid;
} DWM_PLACES;

typedef struct _DWM_MOVE
{
    RECT Rect;
    POINT Offset;
} DWM_MOVE;

static __inline VOID
DwmPlaceReach(const DWM_WIN *Window, const RECT *Shadow, RECT *Reach)
{
    if (Window->AnimFlags != 0)
    {
        SetRect(Reach, Window->AnimX, Window->AnimY, Window->AnimX + Window->AnimCx, Window->AnimY + Window->AnimCy);
        return;
    }
    SetRect(Reach, Window->x, Window->y, Window->x + Window->cx, Window->y + Window->cy);
    if (Window->LayerFlags & DWM_WINDOW_NC_SHADOW)
    {
        Reach->left -= Shadow->left;
        Reach->top -= Shadow->top;
        Reach->right += Shadow->right;
        Reach->bottom += Shadow->bottom;
    }
}

/* The client area in window coordinates, without what the desktop or the frame shows through */
static __inline BOOL
DwmPlaceInner(const DWM_WIN *Window, RECT *Inner)
{
    RECT Rounded;
    LONG Radius = (LONG)Window->CornerRadius;

    SetRectEmpty(Inner);
    if (Window->cx <= 0 || Window->cy <= 0 || Window->ClientWidth <= 0 || Window->ClientHeight <= 0 ||
        Window->AnimFlags != 0 || Window->ContentBackdrop != 0 || Window->BlurRectCount != 0 ||
        (Window->BlurFlags & DWM_BLUR_ENABLE) || Window->BackdropRegion == DWM_BACKDROP_REGION_WINDOW ||
        Window->DCompTargetFlags != 0 ||
        (Window->LayerFlags & (DWM_LWA_COLORKEY | DWM_WINDOW_PREMULTIPLIED_ALPHA | DWM_WINDOW_DX_PREMULTIPLIED_ALPHA |
                               DWM_WINDOW_SHAPED)) ||
        ((Window->LayerFlags & DWM_LWA_ALPHA) && Window->Alpha < 255))
    {
        return FALSE;
    }
    SetRect(Inner, Window->ClientX + (LONG)Window->BackdropNcExtendLeft, Window->ClientY + (LONG)Window->BackdropNcExtend,
            Window->ClientX + Window->ClientWidth - (LONG)Window->BackdropNcExtendRight,
            Window->ClientY + Window->ClientHeight - (LONG)Window->BackdropNcExtendBottom);
    SetRect(&Rounded, Radius, Radius, Window->cx - Radius, Window->cy - Radius);
    return IntersectRect(Inner, Inner, &Rounded);
}

/* Parts that no longer fit are dropped: a move is only a hint */
static __inline VOID
DwmCutParts(RECT *Parts, ULONG *Count, const RECT *Cut)
{
    RECT Kept[DWM_MOVE_PARTS];
    ULONG KeptCount = 0, Index;

    for (Index = 0; Index < *Count; ++Index)
    {
        RECT Part = Parts[Index], Overlap, Pieces[4];
        ULONG PieceCount = 0, Piece;

        if (!IntersectRect(&Overlap, &Part, Cut))
        {
            Pieces[PieceCount++] = Part;
        }
        else
        {
            if (Part.top < Overlap.top)
                SetRect(&Pieces[PieceCount++], Part.left, Part.top, Part.right, Overlap.top);
            if (Overlap.bottom < Part.bottom)
                SetRect(&Pieces[PieceCount++], Part.left, Overlap.bottom, Part.right, Part.bottom);
            if (Part.left < Overlap.left)
                SetRect(&Pieces[PieceCount++], Part.left, Overlap.top, Overlap.left, Overlap.bottom);
            if (Overlap.right < Part.right)
                SetRect(&Pieces[PieceCount++], Overlap.right, Overlap.top, Part.right, Overlap.bottom);
        }
        for (Piece = 0; Piece < PieceCount && KeptCount < DWM_MOVE_PARTS; ++Piece)
            Kept[KeptCount++] = Pieces[Piece];
    }
    memcpy(Parts, Kept, KeptCount * sizeof(Kept[0]));
    *Count = KeptCount;
}

static __inline VOID
DwmRecordPlaces(DWM_PLACES *Places, const DWM_WIN *Windows, ULONG Count, const RECT *Shadow, const RECT *Canvas)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        DWM_PLACE *Place = &Places->Windows[Index];
        const DWM_WIN *Window = &Windows[Index];

        Place->SurfaceId = Window->SurfaceId;
        Place->Generation = Window->Generation;
        Place->X = Window->x;
        Place->Y = Window->y;
        Place->Cx = Window->cx;
        Place->Cy = Window->cy;
        Place->BaseGeneration = Window->BaseGeneration;
        Place->DxGeneration = Window->DxGeneration;
        Place->BaseUpdateId = Window->BaseUpdateId;
        Place->DxUpdateId = Window->DxUpdateId;
        DwmPlaceReach(Window, Shadow, &Place->Reach);
        Place->Movable = DwmPlaceInner(Window, &Place->Inner);
    }
    Places->Count = Count;
    Places->OriginX = Canvas->left;
    Places->OriginY = Canvas->top;
    Places->Width = Canvas->right - Canvas->left;
    Places->Height = Canvas->bottom - Canvas->top;
    Places->Valid = TRUE;
}

/* Windows are ordered bottom first; every rectangle here is in screen coordinates */
static __inline BOOL
DwmFindMove(const DWM_PLACES *Places, const DWM_WIN *Windows, ULONG Count, const RECT *Shadow, const RECT *Canvas,
            const DWM_POINTER *Pointer, DWM_MOVE *Move)
{
    LONGLONG Best = DWM_MOVE_MIN_AREA - 1;
    ULONG Index;

    SetRectEmpty(&Move->Rect);
    Move->Offset.x = Move->Offset.y = 0;
    if (!Places->Valid || Places->OriginX != Canvas->left || Places->OriginY != Canvas->top ||
        Places->Width != Canvas->right - Canvas->left || Places->Height != Canvas->bottom - Canvas->top)
    {
        return FALSE;
    }
    for (Index = 0; Index < Count; ++Index)
    {
        const DWM_WIN *Window = &Windows[Index];
        const DWM_PLACE *Old = NULL;
        RECT Inner, Source, Cut, Parts[DWM_MOVE_PARTS];
        ULONG OldIndex, Above, PartCount = 1, Part;
        LONG Dx, Dy;

        for (OldIndex = 0; OldIndex < Places->Count; ++OldIndex)
        {
            if (Places->Windows[OldIndex].SurfaceId == Window->SurfaceId &&
                Places->Windows[OldIndex].Generation == Window->Generation)
            {
                Old = &Places->Windows[OldIndex];
                break;
            }
        }
        if (Old == NULL || !Old->Movable || !DwmPlaceInner(Window, &Inner))
            continue;
        Dx = Window->x - Old->X;
        Dy = Window->y - Old->Y;
        if ((Dx == 0 && Dy == 0) || Window->cx != Old->Cx || Window->cy != Old->Cy || !EqualRect(&Inner, &Old->Inner) ||
            Window->BaseGeneration != Old->BaseGeneration || Window->BaseUpdateId != Old->BaseUpdateId ||
            Window->DxGeneration != Old->DxGeneration || Window->DxUpdateId != Old->DxUpdateId)
        {
            continue;
        }
        OffsetRect(&Inner, Window->x, Window->y);
        Source = *Canvas;
        OffsetRect(&Source, Dx, Dy);
        if (!IntersectRect(&Parts[0], &Inner, Canvas) || !IntersectRect(&Parts[0], &Parts[0], &Source))
            continue;
        for (Above = Index + 1; Above < Count && PartCount != 0; ++Above)
        {
            DwmPlaceReach(&Windows[Above], Shadow, &Cut);
            DwmCutParts(Parts, &PartCount, &Cut);
        }
        for (Above = OldIndex + 1; Above < Places->Count && PartCount != 0; ++Above)
        {
            Cut = Places->Windows[Above].Reach;
            OffsetRect(&Cut, Dx, Dy);
            DwmCutParts(Parts, &PartCount, &Cut);
        }
        if (!IsRectEmpty(&Pointer->Rect))
            DwmCutParts(Parts, &PartCount, &Pointer->Rect);
        if (!IsRectEmpty(&Pointer->Drawn))
        {
            Cut = Pointer->Drawn;
            OffsetRect(&Cut, Dx, Dy);
            DwmCutParts(Parts, &PartCount, &Cut);
        }
        for (Part = 0; Part < PartCount; ++Part)
        {
            LONGLONG Area = (LONGLONG)(Parts[Part].right - Parts[Part].left) * (Parts[Part].bottom - Parts[Part].top);

            if (Area <= Best)
                continue;
            Best = Area;
            Move->Rect = Parts[Part];
            Move->Offset.x = Dx;
            Move->Offset.y = Dy;
        }
    }
    return !IsRectEmpty(&Move->Rect);
}
